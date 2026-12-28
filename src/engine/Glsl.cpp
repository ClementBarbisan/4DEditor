#include "Glsl.h"
#include "RenderData.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <d3dcompiler.h>
#include <map>
#include <set>
#include <vector>
#include <wrl/client.h>

// Registers hold raw bits (uvec4), as on the real hardware: a register may carry a float now and an integer later.
// Conventions of the result: images are stored top row first as in Direct3D, so vertex shaders flip y; constant buffers
// are uniform blocks B0, B1..; texture t3 read through sampler s2 is the uniform t3_s2.
namespace {
struct Operand { std::string base; std::string swizzle; bool neg = false, abs = false; std::vector<std::string> literal; };   // base: ready to use in GLSL
enum Type { F, I, U };
const char* const kVec[3][5] = { { "", "float", "vec2", "vec3", "vec4" }, { "", "int", "ivec2", "ivec3", "ivec4" }, { "", "uint", "uvec2", "uvec3", "uvec4" } };

struct Translator {
    bool vulkan = false, pixel = false; std::string body, head, error, positionOut; int depth = 1; std::set<int> inputs, outputs; std::string vertexId = "", positionIn = ""; std::set<std::string> samplers; std::map<int, bool> multisampled; bool depthOut = false;

    static std::string Trim(std::string s) { while (!s.empty() && isspace((unsigned char)s[0])) s.erase(0, 1); while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); return s; }
    static std::vector<std::string> Split(const std::string& s) {       // at commas outside brackets
        std::vector<std::string> r; int d = 0; std::string c; for (char ch : s) { if (ch == '(' || ch == '[' || ch == '{') d++; if (ch == ')' || ch == ']' || ch == '}') d--; if (ch == ',' && !d) { r.push_back(Trim(c)); c.clear(); } else c += ch; } if (!Trim(c).empty()) r.push_back(Trim(c)); return r;
    }
    static std::string Literal(const std::string& s) { return s.rfind("0x", 0) == 0 ? s + "u" : std::to_string((unsigned)strtoll(s.c_str(), nullptr, 10)) + "u"; }
    std::string Index(const std::string& s) {                           // "3", "r1.x + 4"
        size_t p = s.find_first_of("rvx"); if (p == std::string::npos) return s;
        std::string e; size_t plus = s.find('+'); std::string a = Trim(s.substr(0, plus)), b = plus == std::string::npos ? "0" : Trim(s.substr(plus + 1)); if (isdigit((unsigned char)a[0])) std::swap(a, b);
        return "int(" + Bits(Parse(a), "x") + ") + " + b;
    }
    Operand Parse(std::string s) {
        Operand o; s = Trim(s); if (s[0] == '-') { o.neg = true; s.erase(0, 1); } if (s[0] == '|') { o.abs = true; s = s.substr(1, s.rfind('|') - 1); }
        if (s.rfind("l(", 0) == 0) { o.literal = Split(s.substr(2, s.rfind(')') - 2)); return o; }
        size_t close = s.rfind(']'), dot = s.find('.', close == std::string::npos ? 0 : close); if (dot != std::string::npos) { o.swizzle = s.substr(dot + 1); s = s.substr(0, dot); }
        size_t open = s.find('['); std::string name = s.substr(0, open), index = open == std::string::npos ? "" : s.substr(open + 1, s.rfind(']') - open - 1);
        o.base = open == std::string::npos ? name : (name == "icb" ? "icb" : name) + "[" + Index(index) + "]"; return o;
    }
    static bool Holds(const std::string& b, char c) { return b[0] == c && b.size() > 1 && isdigit((unsigned char)b[1]); }
    bool IsFloat(const Operand& o) const { return o.base.rfind("cb", 0) == 0 || (Holds(o.base, 'v') && o.base != vertexId) || Holds(o.base, 'o') || o.base == "gl_FragDepth"; }
    // The components of the operand that belong to the components `mask` of the destination.
    static std::string Pick(const Operand& o, const std::string& mask) { if (o.swizzle.size() <= 1) return std::string(mask.size(), o.swizzle.empty() ? 'x' : o.swizzle[0]); std::string r; for (char c : mask) { size_t i = std::string("xyzw").find(c); r += o.swizzle[std::min(i, o.swizzle.size() - 1)]; } return r; }
    std::string Raw(const Operand& o, const std::string& mask, bool& isFloat) {
        const int n = (int)mask.size(); isFloat = false;
        if (!o.literal.empty()) { std::string r; for (char c : mask) { size_t i = o.literal.size() == 1 ? 0 : std::string("xyzw").find(c); r += (r.empty() ? "" : ", ") + Literal(o.literal[i]); } return n == 1 ? r : std::string(kVec[U][n]) + "(" + r + ")"; }
        if (o.base == vertexId) { const std::string id = vulkan ? "uint(gl_VertexIndex)" : "uint(gl_VertexID)"; return n == 1 ? id : std::string(kVec[U][n]) + "(" + id + ")"; }
        isFloat = IsFloat(o); std::string b = Holds(o.base, 'v') ? (o.base == positionIn ? "gl_FragCoord" : (pixel ? "p" : "a") + o.base.substr(1)) : o.base; return b + "." + Pick(o, mask);
    }
    std::string Bits(const Operand& o, const std::string& mask) { if (o.neg || o.abs) return "floatBitsToUint(" + Get(o, mask, F) + ")"; bool f; std::string r = Raw(o, mask, f); return f ? "floatBitsToUint(" + r + ")" : r; }
    std::string Get(const Operand& o, const std::string& mask, Type t) {
        bool f; std::string r = Raw(o, mask, f);
        if (t == F) { if (!o.literal.empty() && Plain(o, mask, r)) {} else if (!f) r = "uintBitsToFloat(" + r + ")"; if (o.abs) r = "abs(" + r + ")"; }
        else { if (f) r = "floatBitsToUint(" + r + ")"; if (t == I || o.neg || o.abs) r = std::string(kVec[I][mask.size()]) + "(" + r + ")"; if (o.abs) r = "abs(" + r + ")"; }
        if (o.neg) r = "(-" + r + ")"; if (t == U && (o.neg || o.abs)) r = std::string(kVec[U][mask.size()]) + "(" + r + ")"; return r;
    }
    static bool Plain(const Operand& o, const std::string& mask, std::string& out) {     // ordinary numbers are easier on the drivers than bit patterns
        std::string r; for (char c : mask) { const std::string& s = o.literal[o.literal.size() == 1 ? 0 : std::string("xyzw").find(c)]; uint32_t b = s.rfind("0x", 0) == 0 ? (uint32_t)strtoul(s.c_str(), nullptr, 16) : (uint32_t)strtoll(s.c_str(), nullptr, 10); float v; memcpy(&v, &b, 4); if ((b & 0x7f800000) == 0x7f800000 || (!(b & 0x7f800000) && b << 1)) return false; char t[48]; snprintf(t, sizeof t, "%.9g", v); std::string x = t; if (x.find_first_of(".e") == std::string::npos) x += ".0"; r += (r.empty() ? "" : ", ") + x; }
        out = mask.size() == 1 ? "(" + r + ")" : std::string(kVec[F][mask.size()]) + "(" + r + ")"; return true;
    }
    void Line(const std::string& s) { body += std::string(depth * 2, ' ') + s + "\n"; }
    static std::string MaskOf(const Operand& d) { return d.swizzle.empty() ? "x" : d.swizzle; }
    void Put(const Operand& d, std::string value, Type t, bool sat = false) {
        if (d.base == "null") return; if (sat) value = "clamp(" + value + ", 0.0, 1.0)"; const size_t n = MaskOf(d).size();
        if (d.base == "oDepth" || d.base == "oDepthGE" || d.base == "oDepthLE") { depthOut = true; Line("gl_FragDepth = " + (t == F ? value : "uintBitsToFloat(uint(" + value + "))") + ";"); return; }
        if (Holds(d.base, 'o')) { if (t == I) value = std::string(kVec[U][n]) + "(" + value + ")"; if (t != F) value = "uintBitsToFloat(" + value + ")"; }
        else value = t == F ? "floatBitsToUint(" + value + ")" : t == I ? std::string(kVec[U][n]) + "(" + value + ")" : value;
        Line(d.base + "." + MaskOf(d) + " = " + value + ";");
    }
    static std::string Bool(const std::string& e, size_t n) { return std::string(kVec[U][n]) + "(" + e + ") * 0xffffffffu"; }

    bool Declare(const std::string& op, const std::string& rest) {
        auto a = Split(rest); auto number = [](const std::string& s) { return atoi(s.c_str() + s.find_first_of("0123456789")); };
        if (op == "dcl_constantbuffer") { std::string l = a[0]; size_t b = l.find('['); int slot = number(l), size = atoi(l.c_str() + b + 1); (void)b;
            static const int full[] = { sizeof(FrameData) / 16, sizeof(ObjectData) / 16, sizeof(PropertyData) / 16 }; if (slot > 2 || size > full[slot]) { error = "unknown constant buffer"; return false; } size = full[slot];      // both halves of a program have to agree
            std::string s = std::to_string(slot); head += (vulkan ? "layout(std140, set = 0, binding = " + s + ")" : std::string("layout(std140)")) + " uniform B" + s + " { vec4 cb" + s + "[" + std::to_string(size) + "]; };\n"; }
        else if (op == "dcl_temps") { int n = atoi(rest.c_str()); for (int i = 0; i < n; i++) head += "uvec4 r" + std::to_string(i) + ";\n"; }
        else if (op == "dcl_indexableTemp") head += "uvec4 " + a[0] + ";\n";
        else if (op == "dcl_input" || op.rfind("dcl_input_ps", 0) == 0 || op == "dcl_input_sgv" || op == "dcl_input_siv") {
            size_t p = 0; std::string l = a[0]; while ((p = l.find(' ')) != std::string::npos) l = l.substr(p + 1); std::string reg = l.substr(0, l.find('.')); const std::string what = a.size() > 1 ? a[1] : "";
            if (what == "vertex_id") vertexId = reg; else if (what == "position") positionIn = reg; else if (what.empty()) inputs.insert(number(reg)); else { error = "unknown input " + what; return false; }
        }
        else if (op == "dcl_output") { if (a[0].rfind("oDepth", 0) != 0) outputs.insert(number(a[0])); }
        else if (op == "dcl_output_siv") { if (a.size() < 2 || a[1] != "position") { error = "unknown output"; return false; } positionOut = a[0].substr(0, a[0].find('.')); outputs.insert(number(a[0])); }
        else if (op.rfind("dcl_resource_texture2d", 0) == 0 || op == "dcl_sampler" || op == "dcl_globalFlags") {}
        else { error = "unsupported declaration " + op; return false; }
        return true;
    }
    std::string Sampler(const Operand& t, const Operand& s, bool compare = false) { std::string n = t.base + "_" + s.base; if (samplers.insert(n).second) head += (vulkan ? "layout(set = 0, binding = " + std::to_string(3 + atoi(t.base.c_str() + 1) * 3 + atoi(s.base.c_str() + 1)) + ") " : "") + std::string("uniform highp ") + (compare ? "sampler2DShadow " : "sampler2D ") + n + ";\n"; return n; }

    bool Instruction(std::string op, const std::string& rest) {
        bool sat = false; if (op.size() > 4 && op.substr(op.size() - 4) == "_sat") { sat = true; op.resize(op.size() - 4); }
        for (const char* t : { "_indexable" }) if (size_t p = op.find(t); p != std::string::npos) op.erase(p, strlen(t));
        std::vector<Operand> a; for (auto& s : Split(rest)) a.push_back(Parse(s)); Operand d = a.empty() ? Operand() : a[0]; std::string m = MaskOf(d); const size_t n = m.size();
        auto f = [&](int i) { return Get(a[i], m, F); }; auto i = [&](int k) { return Get(a[k], m, I); }; auto u = [&](int k) { return Get(a[k], m, U); };
        auto scalarTrue = [&](int k, bool nonzero) { return Bits(a[k], "x") + (nonzero ? " != 0u" : " == 0u"); };
        static const std::map<std::string, std::string> unary = { { "frc", "fract" }, { "round_ne", "roundEven" }, { "round_ni", "floor" }, { "round_pi", "ceil" }, { "round_z", "trunc" }, { "sqrt", "sqrt" }, { "exp", "exp2" }, { "deriv_rtx", "dFdx" }, { "deriv_rty", "dFdy" }, { "deriv_rtx_coarse", "dFdx" }, { "deriv_rty_coarse", "dFdy" }, { "deriv_rtx_fine", "dFdx" }, { "deriv_rty_fine", "dFdy" } };
        static const std::map<std::string, std::pair<const char*, const char*>> compare = { { "lt", { "<", "lessThan" } }, { "ge", { ">=", "greaterThanEqual" } }, { "eq", { "==", "equal" } }, { "ne", { "!=", "notEqual" } } };
        static const std::map<std::string, const char*> binaryF = { { "add", "+" }, { "mul", "*" }, { "div", "/" } }, binaryU = { { "and", "&" }, { "or", "|" }, { "xor", "^" }, { "iadd", "+" } };
        if (auto x = unary.find(op); x != unary.end()) { Put(d, x->second + "(" + f(1) + ")", F, sat); return true; }
        if (auto x = binaryF.find(op); x != binaryF.end()) { Put(d, f(1) + " " + x->second + " " + f(2), F, sat); return true; }
        if (auto x = binaryU.find(op); x != binaryU.end()) { Put(d, u(1) + " " + x->second + " " + u(2), U); return true; }
        Type ct = F; std::string cop = op; if (op == "ilt" || op == "ige" || op == "ieq" || op == "ine") { ct = I; cop = op.substr(1); } else if (op == "ult" || op == "uge") { ct = U; cop = op.substr(1); }
        if (auto x = compare.find(cop); x != compare.end()) { std::string l = Get(a[1], m, ct), r = Get(a[2], m, ct); Put(d, Bool(n == 1 ? l + " " + x->second.first + " " + r : std::string(x->second.second) + "(" + l + ", " + r + ")", n), U); return true; }
        if (op == "mov") { if (sat || a[1].neg || a[1].abs || IsFloat(a[1])) Put(d, f(1), F, sat); else if (Holds(d.base, 'o') || d.base[0] == 'o') Put(d, f(1), F); else Put(d, Bits(a[1], m), U); }
        else if (op == "movc") {      // chosen per component
            std::string x = Bits(a[2], m), y = Bits(a[3], m), c = Bits(a[1], m); if (sat) { x = f(2); y = f(3); }
            std::string v = n == 1 ? "(" + c + " != 0u ? " + x + " : " + y + ")" : ""; if (n > 1) { const char* k = kVec[U][n]; std::string s = std::string(k) + "(notEqual(" + c + ", " + k + "(0u))) * 0xffffffffu"; Line("{ " + std::string(k) + " s_ = " + s + ";"); v = "((" + Bits(a[2], m) + " & s_) | (" + Bits(a[3], m) + " & ~s_))"; if (sat) v = "uintBitsToFloat(" + v + ")"; }
            Put(d, v, sat ? F : U, sat); if (n > 1) Line("}");
        }
        else if (op == "mad") Put(d, f(1) + " * " + f(2) + " + " + f(3), F, sat);
        else if (op == "dp2" || op == "dp3" || op == "dp4") { std::string k = std::string("xyzw").substr(0, op[2] - '0'), v = "dot(" + Get(a[1], k, F) + ", " + Get(a[2], k, F) + ")"; Put(d, n == 1 ? v : std::string(kVec[F][n]) + "(" + v + ")", F, sat); }
        else if (op == "max" || op == "min") Put(d, op + "(" + f(1) + ", " + f(2) + ")", F, sat);
        else if (op == "rsq") Put(d, "inversesqrt(" + f(1) + ")", F, sat);
        else if (op == "rcp") Put(d, "1.0 / " + f(1), F, sat);
        else if (op == "log") Put(d, "log2(max(" + f(1) + ", 1.17549435e-38))", F, sat);     // log2(0) is undefined in GLSL
        else if (op == "sincos") { Operand c = a[1]; std::string both = "{ "; Line("{"); depth++; for (int k = 0; k < 2; k++) if (a[k].base != "null") { std::string mk = MaskOf(a[k]); Line(std::string(kVec[F][mk.size()]) + (k ? " c_ = cos(" : " s_ = sin(") + Get(a[2], mk, F) + ");"); } for (int k = 0; k < 2; k++) if (a[k].base != "null") Put(a[k], k ? "c_" : "s_", F, sat); depth--; Line("}"); }
        else if (op == "imad" || op == "umad") Put(d, u(1) + " * " + u(2) + " + " + u(3), U);
        else if (op == "imul" || op == "umul") { if (a[0].base != "null") { error = "64-bit multiplication is not supported"; return false; } m = MaskOf(a[1]); Put(a[1], Get(a[2], m, U) + " * " + Get(a[3], m, U), U); }
        else if (op == "udiv") {
            Line("{"); depth++; const char* names[2] = { "q_", "m_" };
            for (int k = 0; k < 2; k++) if (a[k].base != "null") { std::string mk = MaskOf(a[k]), y = Get(a[3], mk, U); const char* t = kVec[U][mk.size()]; Line(std::string(t) + " " + names[k] + " = " + Get(a[2], mk, U) + (k ? " % " : " / ") + "max(" + y + ", " + t + "(1u));"); }
            for (int k = 0; k < 2; k++) if (a[k].base != "null") Put(a[k], names[k], U); depth--; Line("}");
        }
        else if (op == "ineg") Put(d, "-" + i(1), I);
        else if (op == "imax" || op == "imin") Put(d, op.substr(1) + "(" + i(1) + ", " + i(2) + ")", I);
        else if (op == "umax" || op == "umin") Put(d, op.substr(1) + "(" + u(1) + ", " + u(2) + ")", U);
        else if (op == "not") Put(d, "~" + u(1), U);
        else if (op == "ishl") Put(d, u(1) + " << (" + u(2) + " & 31u)", U);
        else if (op == "ushr") Put(d, u(1) + " >> (" + u(2) + " & 31u)", U);
        else if (op == "ishr") Put(d, i(1) + " >> (" + u(2) + " & 31u)", I);
        else if (op == "ftoi") Put(d, std::string(kVec[I][n]) + "(" + f(1) + ")", I);
        else if (op == "ftou") Put(d, std::string(kVec[U][n]) + "(max(" + f(1) + ", 0.0))", U);
        else if (op == "itof") Put(d, std::string(kVec[F][n]) + "(" + i(1) + ")", F, sat);
        else if (op == "utof") Put(d, std::string(kVec[F][n]) + "(" + u(1) + ")", F, sat);
        else if (op == "ubfe" || op == "ibfe") Put(d, op + "_(" + Get(a[1], m, U) + ", " + Get(a[2], m, U) + ", " + Get(a[3], m, U) + ")", U);
        else if (op == "bfi") Put(d, "bfi_(" + u(1) + ", " + u(2) + ", " + u(3) + ", " + u(4) + ")", U);
        else if (op.rfind("sample", 0) == 0 || op == "ld" || op == "lod") {
            const Operand& tex = a[2]; std::string uv = Get(a[1], "xy", F), v; Operand r = tex; if (r.swizzle.empty()) r.swizzle = "xyzw";
            if (op == "sample") v = "texture(" + Sampler(tex, a[3]) + ", " + uv + ")";
            else if (op == "sample_b") v = "texture(" + Sampler(tex, a[3]) + ", " + uv + ", " + Get(a[4], "x", F) + ")";
            else if (op == "sample_l") v = "textureLod(" + Sampler(tex, a[3]) + ", " + uv + ", " + Get(a[4], "x", F) + ")";
            else if (op == "sample_d") v = "textureGrad(" + Sampler(tex, a[3]) + ", " + uv + ", " + Get(a[4], "xy", F) + ", " + Get(a[5], "xy", F) + ")";
            else if (op == "sample_c_lz" || op == "sample_c") { v = "textureLod(" + Sampler(tex, a[3], true) + ", vec3(" + uv + ", " + Get(a[4], "x", F) + "), 0.0)"; Put(d, n == 1 ? v : std::string(kVec[F][n]) + "(" + v + ")", F, sat); return true; }
            else if (op == "ld") { Operand none; none.base = "s2"; v = "texelFetch(" + Sampler(tex, none) + ", " + Get(a[1], "xy", I) + ", " + Get(a[1], "w", I) + ")"; }
            else { error = "unsupported instruction " + op; return false; }
            Put(d, v + "." + Pick(r, m), F, sat);
        }
        else if (op == "resinfo") { Operand none; none.base = "s2"; Line("{ vec4 z_ = vec4(vec2(textureSize(" + Sampler(a[2], none) + ", " + Get(a[1], "x", I) + ")), 0.0, 1.0);"); Operand r = a[2]; if (r.swizzle.empty()) r.swizzle = "xyzw"; Put(d, "z_." + Pick(r, m), F); Line("}"); }
        else if (op == "resinfo_uint") { Operand none; none.base = "s2"; Line("{ uvec4 z_ = uvec4(uvec2(textureSize(" + Sampler(a[2], none) + ", " + Get(a[1], "x", I) + ")), 0u, 1u);"); Operand r = a[2]; if (r.swizzle.empty()) r.swizzle = "xyzw"; Put(d, "z_." + Pick(r, m), U); Line("}"); }
        else if (op == "discard_z" || op == "discard_nz") Line("if (" + scalarTrue(0, op == "discard_nz") + ") discard;");
        else if (op == "if_z" || op == "if_nz") { Line("if (" + scalarTrue(0, op == "if_nz") + ") {"); depth++; }
        else if (op == "else") { depth--; Line("} else {"); depth++; }
        else if (op == "endif" || op == "endloop" || op == "endswitch") { depth--; Line("}"); }
        else if (op == "loop") { Line("while (true) {"); depth++; }
        else if (op == "break" || op == "continue") Line(op + ";");
        else if (op == "breakc_z" || op == "breakc_nz") Line("if (" + scalarTrue(0, op == "breakc_nz") + ") break;");
        else if (op == "continuec_z" || op == "continuec_nz") Line("if (" + scalarTrue(0, op == "continuec_nz") + ") continue;");
        else if (op == "switch") { Line("switch (int(" + Bits(a[0], "x") + ")) {"); depth++; }
        else if (op == "case") Line("case " + std::to_string((int)strtoul(a[0].literal[0].c_str(), nullptr, 0)) + ":"); else if (op == "default") Line("default:");
        else if (op == "ret") Line("return;"); else if (op == "retc_z" || op == "retc_nz") Line("if (" + scalarTrue(0, op == "retc_nz") + ") return;");
        else if (op == "nop") {} else { error = "unsupported instruction " + op; return false; }
        return true;
    }
    bool Run(const std::string& text, std::string& out) {
        std::vector<std::string> lines; for (size_t b = 0; b < text.size();) { size_t e = std::min(text.find('\n', b), text.size()); std::string l = Trim(text.substr(b, e - b)); b = e + 1; if (l.rfind("//", 0) != 0 && !l.empty()) lines.push_back(l); }
        if (lines.empty()) return false; pixel = lines[0].rfind("ps_", 0) == 0;
        for (size_t k = 1; k < lines.size(); k++) {
            std::string l = lines[k];
            if (l.rfind("dcl_immediateConstantBuffer", 0) == 0) {
                while (std::count(l.begin(), l.end(), '{') > std::count(l.begin(), l.end(), '}') && k + 1 < lines.size()) l += " " + lines[++k];
                std::string in = l.substr(l.find('{') + 1); in = in.substr(0, in.rfind('}')); auto rows = Split(in); std::string r; for (auto& row : rows) { auto v = Split(row.substr(1, row.rfind('}') - 1)); r += std::string(r.empty() ? "" : ", ") + "uvec4("; for (size_t c = 0; c < 4; c++) r += (c ? ", " : "") + Literal(v[c]); r += ")"; }
                std::string size = std::to_string(rows.size()); head += "const uvec4 icb[" + size + "] = uvec4[" + size + "](" + r + ");\n"; continue;
            }
            size_t sp = l.find(' '); std::string op = l.substr(0, sp), rest = sp == std::string::npos ? "" : Trim(l.substr(sp + 1));
            if (op.rfind("dcl_", 0) == 0) { size_t p = op.find('('); if (p != std::string::npos) op.resize(p); if (!Declare(op, rest)) return false; continue; }
            // "sample_indexable(texture2d)(float,float,float,float) r0.x, ..." and "mul [precise] r0.x, ..."
            if (size_t p = l.find('('); p != std::string::npos && p < (sp == std::string::npos ? l.size() : sp)) {
                op = l.substr(0, p); size_t q = p; while (q < l.size() && l[q] == '(') { q = l.find(')', q) + 1; } rest = Trim(l.substr(q)); if (op == "resinfo") {} }
            if (!rest.empty() && rest[0] == '[') rest = Trim(rest.substr(rest.find(']') + 1));
            if (op == "resinfo_indexable" && l.find("_uint") != std::string::npos) op = "resinfo_uint";
            if (!Instruction(op, rest)) { error += " (" + l + ")"; return false; }
        }
        out = std::string(vulkan ? "#version 450\n" : "#version 300 es\n") + "precision highp float; precision highp int;\n";
        for (int x : inputs) out += (pixel ? (vulkan ? "layout(location = " + std::to_string(x) + ") " : "") + "in vec4 p" : "layout(location = " + std::to_string(x) + ") in vec4 a") + std::to_string(x) + ";\n";
        for (int x : outputs) { std::string s = std::to_string(x); if (pixel) out += "layout(location = " + s + ") out vec4 o" + s + ";\n"; else if ("o" + s == positionOut) out += "vec4 o" + s + ";\n"; else out += (vulkan ? "layout(location = " + s + ") " : "") + "out vec4 p" + s + ";\nvec4 o" + s + ";\n"; }
        out += head;
        if (body.find("bfe_(") != std::string::npos) for (const char* t : { "uint", "uvec2", "uvec3", "uvec4" }) { std::string v = t, s = v == "uint" ? "int" : "i" + v.substr(1);
            out += v + " ubfe_(" + v + " w, " + v + " o, " + v + " x) { return (x >> o) & ((" + v + "(1u) << w) - " + v + "(1u)); }\n" + v + " ibfe_(" + v + " w, " + v + " o, " + v + " x) { return " + v + "(" + s + "(x << (" + v + "(32u) - w - o)) >> (" + v + "(32u) - w)); }\n"; }
        if (body.find("bfi_(") != std::string::npos) for (const char* t : { "uint", "uvec2", "uvec3", "uvec4" }) { std::string v = t; out += v + " bfi_(" + v + " w, " + v + " o, " + v + " x, " + v + " y) { " + v + " m = ((" + v + "(1u) << w) - " + v + "(1u)) << o; return ((x << o) & m) | (y & ~m); }\n"; }
        out += "void run() {\n" + body + "}\nvoid main() {\n  run();\n";
        if (!pixel) { for (int x : outputs) { std::string s = std::to_string(x); if ("o" + s != positionOut) out += "  p" + s + " = o" + s + ";\n"; } out += "  gl_Position = vec4(" + positionOut + ".x, -" + positionOut + ".y, " + positionOut + (vulkan ? ".z, " : ".z * 2.0 - " + positionOut + ".w, ") + positionOut + ".w);\n"; }
        out += "}\n"; return true;
    }
};
}
bool ToGlsl(ID3D10Blob* compiled, std::string& glsl, std::string& error, bool vulkan) {
    Microsoft::WRL::ComPtr<ID3DBlob> text; if (FAILED(D3DDisassemble(compiled->GetBufferPointer(), compiled->GetBufferSize(), D3D_DISASM_PRINT_HEX_LITERALS, nullptr, &text))) { error = "the shader could not be read back"; return false; }
    Translator t; t.vulkan = vulkan; if (t.Run(std::string((const char*)text->GetBufferPointer(), strnlen((const char*)text->GetBufferPointer(), text->GetBufferSize())), glsl)) return true; error = t.error; return false;
}
