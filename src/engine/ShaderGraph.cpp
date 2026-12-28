#include "ShaderGraph.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <set>

// In the code below $a to $f are the inputs, $v is a variable of this node, $T its type, $p its value or property,
// $i and $j the two axes of its plane.
const std::vector<GraphType>& GraphTypes() {
    using T = GraphType; const Vec4 one(1, 1, 1, 1), half(.5f, .5f, .5f, .5f);
    static const char *place = "@place", *uv = "s.uv";
    static const std::vector<GraphType> types = {
        { "Material Output", "Output", "What the surface looks like. Inputs that are not connected keep the material's own settings.", T::Material, T::Output,
            { { "Color", 3, {}, "" }, { "Emission", 3, {}, "" }, { "Opacity", 1, {}, "" }, { "Roughness", 1, {}, "" }, { "Specular", 1, {}, "" }, { "Normal", 4, {}, "" }, { "Unlit", 1, {}, "" } }, {} },
        { "Screen Output", "Output", "The new color of each pixel.", T::Fullscreen, T::Output, { { "Color", 3, {}, "" } }, {} },

        { "Number", "Values", "A number. Tick Inspector to change it per material.", T::Both, T::Value, {}, { { "Value", 1, "$p" } } },
        { "Color", "Values", "A color. Tick Inspector to change it per material.", T::Both, T::Value, {}, { { "Color", 3, "$p.rgb" }, { "Alpha", 1, "$p.a" } } },
        { "Vector", "Values", "Four numbers: a 4D position or direction.", T::Both, T::Value, {}, { { "Vector", 4, "$p" } } },
        { "Switch", "Values", "On or off, changed in the Inspector or by a script.", T::Both, T::Value, { { "On", 0, one }, { "Off", 0 } }, { { "Result", 0, "($p ? $a : $b)" } } },
        { "Time", "Values", "Seconds, for movement.", T::Both, T::Plain, { { "Speed", 1, one } }, { { "Time", 1, "(time * $a)" }, { "Wave", 1, "(sin(time * $a) * 0.5 + 0.5)" } } },

        { "Material Color", "Surface", "Color and opacity from the material, with its texture and pattern.", T::Material, T::Plain, {}, { { "Color", 3, "s.color" }, { "Opacity", 1, "s.opacity" } } },
        { "Position", "Surface", "4D position: in the scene, or in the object's own axes.", T::Material, T::Plain, {}, { { "Scene", 4, "s.world" }, { "Object", 4, "s.position" } } },
        { "Normal", "Surface", "4D direction the surface faces: in the scene, or in the object's own axes.", T::Material, T::Plain, {}, { { "Scene", 4, "s.normal" }, { "Object", 4, "s.localNormal" } } },
        { "View", "Surface", "Facing is 1 towards the camera and 0 at the rim. Distance is from the camera.", T::Material, T::Plain, {}, { { "Facing", 1, "s.facing" }, { "Distance", 1, "s.distance" } } },
        { "Rim", "Surface", "Strong where the surface turns away from the camera.", T::Material, T::Plain, { { "Sharpness", 1, { 3, 0, 0, 0 } } }, { { "Rim", 1, "pow(saturate(1 - s.facing), max($a, 0.01))" } } },

        { "Particle", "Surface", "For particles: age from 0 to 1, a number that differs between particles, and the place in the picture.", T::Material, T::Plain, {}, { { "Age", 1, "s.age" }, { "Random", 1, "s.random" }, { "Position", 2, "s.uv" } } },

        { "Screen", "Screen", "The pixel being changed. Depth is the distance along the view.", T::Fullscreen, T::Plain, {}, { { "Color", 3, "s.color" }, { "Position", 2, "s.uv" }, { "Depth", 1, "s.depth" }, { "Stencil", 1, "(float)s.stencil" } } },
        { "Screen At", "Screen", "The image at another place, from 0, 0 at the top left to 1, 1.", T::Fullscreen, T::Plain, { { "Position", 2, {}, uv } }, { { "Color", 3, "ScreenColor($a)" }, { "Depth", 1, "ScreenDepth($a)" }, { "Stencil", 1, "(float)ScreenStencil($a)" } } },
        { "Scene Position", "Screen", "4D position of what is visible there.", T::Fullscreen, T::Plain, { { "Position", 2, {}, uv } }, { { "Position", 4, "ScreenWorld($a)" } } },
        { "Pixel Size", "Screen", "Size of a pixel. Add it to a position to reach the next one.", T::Fullscreen, T::Plain, { { "Pixels", 1, one } }, { { "Right", 2, "float2($a / gScreen.x, 0)" }, { "Down", 2, "float2(0, $a / gScreen.y)" } } },
        { "Blur", "Screen", "Average of the image around a place.", T::Fullscreen, T::Plain, { { "Position", 2, {}, uv }, { "Radius", 1, { 4, 0, 0, 0 } } }, { { "Color", 3, "$v" } },
            "float3 $v = 0; { [unroll] for (int k = 0; k < 16; k++) { float r = sqrt((k + 0.5) / 16), t = k * 2.39996; $v += ScreenColor($a + float2(cos(t), sin(t)) * r * $b / gScreen.xy) / 16; } }" },
        { "Edges", "Screen", "Lines where the depth or the stencil value changes.", T::Fullscreen, T::Plain, { { "Width", 1, { 1.5f, 0, 0, 0 } } }, { { "Depth", 1, "$v.x" }, { "Stencil", 1, "$v.y" } },
            "float2 $v = 0; { float sum = 0; [unroll] for (int k = 0; k < 4; k++) { float2 q = s.uv + float2(k == 0 ? 1 : k == 1 ? -1 : 0, k == 2 ? 1 : k == 3 ? -1 : 0) * $a / gScreen.xy; sum += 1 / ScreenDepth(q); $v.y = max($v.y, ScreenStencil(q) != s.stencil ? 1 : 0); } $v.x = smoothstep(0.01, 0.04, abs(sum * s.depth - 4)); }" },

        { "Texture", "Textures", "Wraps an image around the 4D shape.", T::Material, T::Texture, { { "Size", 1, one } }, { { "Color", 3, "$v.rgb" }, { "Alpha", 1, "$v.a" } }, "float4 $v = SampleSurface($p, s, max($a, 0.001));" },
        { "Texture At", "Textures", "An image, read at a place: x and y from 0 to 1, repeating.", T::Both, T::Texture, { { "Position", 2, {}, place } }, { { "Color", 3, "$v.rgb" }, { "Alpha", 1, "$v.a" } }, "float4 $v = $p.Sample(gImageSampler, $a);" },

        { "Add", "Math", "A + B", T::Both, T::Plain, { { "A", 0 }, { "B", 0 } }, { { "Result", 0, "($a + $b)" } } },
        { "Subtract", "Math", "A - B", T::Both, T::Plain, { { "A", 0 }, { "B", 0 } }, { { "Result", 0, "($a - $b)" } } },
        { "Multiply", "Math", "A x B", T::Both, T::Plain, { { "A", 0, one }, { "B", 0, one } }, { { "Result", 0, "($a * $b)" } } },
        { "Divide", "Math", "A / B. Dividing by zero gives a very large number.", T::Both, T::Plain, { { "A", 0, one }, { "B", 0, one } }, { { "Result", 0, "($a / ($b == 0 ? 1e-6 : $b))" } } },
        { "Power", "Math", "A to the power of B, for A above 0.", T::Both, T::Plain, { { "A", 0, one }, { "B", 0, { 2, 2, 2, 2 } } }, { { "Result", 0, "pow(max($a, 1e-6), $b)" } } },
        { "Mix", "Math", "A where Amount is 0, B where it is 1.", T::Both, T::Plain, { { "A", 0 }, { "B", 0, one }, { "Amount", 0, half } }, { { "Result", 0, "lerp($a, $b, $c)" } } },
        { "Remap", "Math", "Moves a value from one range to another.", T::Both, T::Plain, { { "Value", 0 }, { "From Min", 1, { -1, 0, 0, 0 } }, { "From Max", 1, one }, { "To Min", 1 }, { "To Max", 1, one } }, { { "Result", 0, "($d + ($a - $b) / ($c == $b ? 1e-6 : $c - $b) * ($e - $d))" } } },
        { "Clamp", "Math", "Keeps a value between two limits.", T::Both, T::Plain, { { "Value", 0 }, { "Min", 0 }, { "Max", 0, one } }, { { "Result", 0, "min(max($a, $b), $c)" } } },
        { "Step", "Math", "0 below the edge and 1 above. Softness blurs the edge.", T::Both, T::Plain, { { "Value", 0 }, { "Edge", 0, half }, { "Softness", 1 } }, { { "Result", 0, "smoothstep($b - max($c, 1e-5), $b + max($c, 1e-5), $a)" } } },
        { "If Greater", "Math", "Then where A is greater than B, otherwise Else.", T::Both, T::Plain, { { "A", 1 }, { "B", 1, half }, { "Then", 0, one }, { "Else", 0 } }, { { "Result", 0, "($a > $b ? $c : $d)" } } },
        { "Minimum", "Math", "The smaller one", T::Both, T::Plain, { { "A", 0 }, { "B", 0 } }, { { "Result", 0, "min($a, $b)" } } },
        { "Maximum", "Math", "The larger one", T::Both, T::Plain, { { "A", 0 }, { "B", 0 } }, { { "Result", 0, "max($a, $b)" } } },
        { "One Minus", "Math", "1 - A", T::Both, T::Plain, { { "A", 0 } }, { { "Result", 0, "(1 - $a)" } } },
        { "Absolute", "Math", "Without its sign", T::Both, T::Plain, { { "A", 0 } }, { { "Result", 0, "abs($a)" } } },
        { "Fraction", "Math", "The part after the decimal point: repeats from 0 to 1.", T::Both, T::Plain, { { "A", 0 } }, { { "Fraction", 0, "frac($a)" }, { "Whole", 0, "floor($a)" } } },
        { "Square Root", "Math", "", T::Both, T::Plain, { { "A", 0 } }, { { "Result", 0, "sqrt(max($a, 0))" } } },
        { "Sine", "Math", "Smooth waves from -1 to 1.", T::Both, T::Plain, { { "Angle", 0 } }, { { "Sine", 0, "sin($a)" }, { "Cosine", 0, "cos($a)" } } },
        { "Steps", "Math", "Rounds a value from 0 to 1 to a number of steps.", T::Both, T::Plain, { { "Value", 0 }, { "Steps", 1, { 4, 0, 0, 0 } } }, { { "Result", 0, "(floor(saturate($a) * max($b, 1) * 0.9999) / max($b - 1, 1))" } } },

        { "Combine", "Vectors", "Puts four numbers into a vector.", T::Both, T::Plain, { { "X", 1 }, { "Y", 1 }, { "Z", 1 }, { "W", 1 } }, { { "XYZW", 4, "float4($a, $b, $c, $d)" }, { "XYZ", 3, "float3($a, $b, $c)" }, { "XY", 2, "float2($a, $b)" } } },
        { "Split", "Vectors", "The four numbers of a vector.", T::Both, T::Plain, { { "Vector", 4 } }, { { "X", 1, "$a.x" }, { "Y", 1, "$a.y" }, { "Z", 1, "$a.z" }, { "W", 1, "$a.w" } } },
        { "Dot", "Vectors", "How far two directions agree.", T::Both, T::Plain, { { "A", 4 }, { "B", 4 } }, { { "Result", 1, "dot($a, $b)" } } },
        { "Distance", "Vectors", "Between two 4D points.", T::Both, T::Plain, { { "A", 4, {}, place }, { "B", 4 } }, { { "Result", 1, "distance($a, $b)" } } },
        { "Normalize", "Vectors", "The same direction with length 1.", T::Both, T::Plain, { { "Vector", 4, {}, place } }, { { "Direction", 4, "($a / max(length($a), 1e-6))" }, { "Length", 1, "length($a)" } } },
        { "Rotate 4D", "Vectors", "Turns a position in one of the six planes of 4D space.", T::Both, T::Plane, { { "Vector", 4, {}, place }, { "Degrees", 1, { 45, 0, 0, 0 } } }, { { "Result", 4, "$v" } },
            "float4 $v = $a; { float sn, cs; sincos(radians($b), sn, cs); float p = $v.$i, q = $v.$j; $v.$i = p * cs - q * sn; $v.$j = p * sn + q * cs; }" },

        { "Noise", "Patterns", "Smooth random clouds in 4D. Detail 1 has fine layers too.", T::Both, T::Plain, { { "Position", 4, {}, place }, { "Scale", 1, { 2, 0, 0, 0 } }, { "Detail", 1, one } }, { { "Value", 1, "$v" } }, "float $v = 0; { float4 p = $a * $b; $v = lerp(Noise(p), Fbm(p), saturate($c)); }" },
        { "Checker", "Patterns", "Boxes in all four directions, 0 or 1.", T::Both, T::Plain, { { "Position", 4, {}, place }, { "Size", 1, half } }, { { "Value", 1, "(frac(dot(floor($a / max(abs($b), 1e-4) + 0.001), 0.5)) * 2)" } } },
        { "Stripes", "Patterns", "Lines along one value, 0 or 1.", T::Both, T::Plain, { { "Value", 1 }, { "Count", 1, { 4, 0, 0, 0 } }, { "Width", 1, half }, { "Softness", 1, { .02f, 0, 0, 0 } } }, { { "Value", 1, "(1 - smoothstep($c - $d - 1e-4, $c + $d + 1e-4, abs(frac($a * $b) - 0.5) * 2))" } } },
        { "Spots", "Patterns", "Round spots in all four directions, 0 or 1.", T::Both, T::Plain, { { "Position", 4, {}, place }, { "Size", 1, half }, { "Radius", 1, { .35f, 0, 0, 0 } } }, { { "Value", 1, "(1 - smoothstep($c - 0.03, $c + 0.03, length(frac($a / max(abs($b), 1e-4)) - 0.5)))" } } },

        { "Hue", "Colors", "A color of the rainbow; 0 and 1 are red.", T::Both, T::Plain, { { "Hue", 1 }, { "Saturation", 1, one }, { "Brightness", 1, one } }, { { "Color", 3, "($c * lerp(float3(1, 1, 1), saturate(abs(frac($a + float3(0, 2, 1) / 3) * 6 - 3) - 1), $b))" } } },
        { "Gray", "Colors", "Brightness of a color.", T::Both, T::Plain, { { "Color", 3 } }, { { "Value", 1, "dot($a, float3(0.299, 0.587, 0.114))" } } },
        { "Adjust Color", "Colors", "Brightness, contrast and saturation; 1 changes nothing.", T::Both, T::Plain, { { "Color", 3 }, { "Brightness", 1, one }, { "Contrast", 1, one }, { "Saturation", 1, one } }, { { "Color", 3, "max((lerp((float3)dot($a, float3(0.299, 0.587, 0.114)), $a, $d) - 0.5) * $c + 0.5, 0) * $b" } } },

        { "HLSL", "Advanced", "Your own expression with A, B, C and D, each four numbers. For example: float4(A.rgb * B.x, 1)", T::Both, T::Code, { { "A", 4 }, { "B", 4 }, { "C", 4 }, { "D", 4 } }, { { "Result", 4, "$v" } }, "float4 $v = 0; { float4 A = $a, B = $b, C = $c, D = $d; $v = (float4)(\n$p\n); }" },
    };
    return types;
}
const GraphType* FindGraphType(const std::string& name) { for (auto& t : GraphTypes()) if (name == t.name) return &t; return nullptr; }

GraphNode* ShaderGraph::Find(int id) { for (auto& n : nodes) if (n.id == id) return &n; return nullptr; }
GraphNode& ShaderGraph::Add(const std::string& type, float x, float y) {
    GraphNode n; n.id = nextId++; n.type = type; n.x = x; n.y = y;
    if (auto* t = FindGraphType(type)) for (auto& p : t->in) n.in.push_back(p.value);
    if (type == "HLSL") n.text = "A + B";
    if (type == "Vector") n.value = {};
    nodes.push_back(n); return nodes.back();
}
void ShaderGraph::Remove(int id) {
    nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](auto& n) { return n.id == id; }), nodes.end());
    links.erase(std::remove_if(links.begin(), links.end(), [&](auto& l) { return l.from == id || l.to == id; }), links.end());
}
const GraphLink* ShaderGraph::InputOf(int node, int input) const { for (auto& l : links) if (l.to == node && l.input == input) return &l; return nullptr; }
bool ShaderGraph::Reaches(int from, int to) const {
    std::vector<int> open{ from }; std::set<int> seen;
    while (!open.empty()) { int n = open.back(); open.pop_back(); if (n == to) return true; if (!seen.insert(n).second) continue; for (auto& l : links) if (l.from == n) open.push_back(l.to); }
    return false;
}
bool ShaderGraph::Connect(GraphLink l) {
    if (Reaches(l.to, l.from)) return false;
    links.erase(std::remove_if(links.begin(), links.end(), [&](auto& o) { return o.to == l.to && o.input == l.input; }), links.end());
    links.push_back(l); return true;
}

ShaderGraph ShaderGraph::New(bool full) {
    ShaderGraph g; g.fullscreen = full;
    auto put = [&](const char* type, float x, float y) { return g.Add(type, x, y).id; };
    if (full) {
        int screen = put("Screen", 0, 60), adjust = put("Adjust Color", 240, 40), out = put("Screen Output", 500, 60);
        g.Find(adjust)->in[2] = { 1.15f, 0, 0, 0 }; g.Find(adjust)->in[3] = { 1.2f, 0, 0, 0 };
        g.Connect({ screen, 0, adjust, 0 }); g.Connect({ adjust, 0, out, 0 });
    } else {
        int base = put("Material Color", 240, 0), color = put("Color", 0, 130), rim = put("Rim", 0, 320), glow = put("Multiply", 260, 180), out = put("Material Output", 520, 40);
        auto* c = g.Find(color); c->name = "glow"; c->exposed = true; c->value = { 0.2f, 0.7f, 1, 1 };
        g.Connect({ base, 0, out, 0 }); g.Connect({ color, 0, glow, 0 }); g.Connect({ rim, 0, glow, 1 }); g.Connect({ glow, 0, out, 1 });
    }
    return g;
}

namespace {
Json ToJson(const Vec4& v) { Json a = Json::MakeArray(); for (float f : { v.x, v.y, v.z, v.w }) a.arr.push_back(f); return a; }
Vec4 ToVec(const Json* j, Vec4 d) { if (j && j->arr.size() == 4) d = { j->arr[0].FloatOr(0), j->arr[1].FloatOr(0), j->arr[2].FloatOr(0), j->arr[3].FloatOr(0) }; return d; }
int ToInt(const Json* j) { double n = j && j->type == Json::Number ? j->num : 0; return n > -1e9 && n < 1e9 ? (int)n : 0; }
std::string Num(float f) { if (!std::isfinite(f)) f = 0; char b[40]; snprintf(b, sizeof b, "%.7g", f); std::string s = b; if (s.find_first_of(".e") == std::string::npos) s += ".0"; return f < 0 ? "(" + s + ")" : s; }
std::string Type(int n) { return n == 1 ? "float" : "float" + std::to_string(n); }
// Fits a value of one width to another: a single number is repeated, the rest is cut off or filled with zeros.
std::string Fit(const std::string& e, int from, int to) {
    static const char* first[] = { "", ".x", ".xy", ".xyz", "" };
    if (from == to) return e;
    if (from == 1) return "((" + Type(to) + ")" + e + ")";
    if (from > to) return e + first[to];
    std::string r = Type(to) + "(" + e; for (int i = from; i < to; i++) r += ", 0"; return r + ")";
}
bool Reserved(const std::string& n) {
    static const std::set<std::string> words = { "time", "s", "surface", "fullscreen", "float", "float2", "float3", "float4", "int", "bool", "color", "vector", "texture", "property", "range", "if", "else", "for", "while", "do", "return", "in", "out", "inout", "static", "const", "struct", "void", "true", "false", "discard", "uniform", "register", "half", "double", "uint", "matrix", "string", "sampler", "technique", "pass", "line", "point", "triangle", "switch", "case", "default", "break", "continue", "sin", "cos", "abs", "min", "max", "pow", "lerp", "frac", "floor", "dot", "length", "distance", "normalize", "saturate", "clamp", "step", "smoothstep", "sqrt", "exp", "log", "clip", "mul", "cross", "reflect", "sign", "round", "ceil", "Noise", "Fbm", "Hash", "Project", "Lit", "SurfaceInfo", "ScreenInfo", "SampleSurface", "shared", "volatile", "extern", "precise", "namespace", "class", "interface", "export", "linear", "centroid", "sample", "groupshared", "typedef", "cbuffer", "tbuffer", "packoffset", "asm", "compile" };
    return words.count(n) || (n.size() > 1 && (n[0] == 'g' || n[0] == 'o') && isupper((unsigned char)n[1])) || n.rfind("Screen", 0) == 0 || n.rfind("To", 0) == 0;
}
std::string Identifier(const std::string& name) {
    std::string r; for (char c : name) r += isalnum((unsigned char)c) ? c : '_';
    if (r.empty() || isdigit((unsigned char)r[0])) r = "_" + r;
    if (Reserved(r)) r += "_";
    return r;
}
}

std::string ShaderGraph::Save() const {
    Json j = Json::MakeObject(), a = Json::MakeArray(), b = Json::MakeArray(); j.Set("kind", fullscreen ? "fullscreen" : "material");
    for (auto& n : nodes) {
        Json o = Json::MakeObject(); auto* t = FindGraphType(n.type); o.Set("id", n.id); o.Set("type", n.type); o.Set("x", n.x); o.Set("y", n.y);
        if (!n.in.empty()) { Json v = Json::MakeArray(); for (auto& i : n.in) v.arr.push_back(ToJson(i)); o.Set("inputs", v); }
        if (t && t->kind == GraphType::Value) { o.Set("value", ToJson(n.value)); o.Set("exposed", n.exposed); if (n.min < n.max) { o.Set("min", n.min); o.Set("max", n.max); } }
        if (!n.name.empty()) o.Set("name", n.name);
        if (!n.text.empty()) o.Set("text", n.text);
        if (n.plane) o.Set("plane", n.plane);
        a.arr.push_back(o);
    }
    for (auto& l : links) { Json v = Json::MakeArray(); for (int i : { l.from, l.output, l.to, l.input }) v.arr.push_back(i); b.arr.push_back(v); }
    j.Set("nodes", a); j.Set("links", b); return j.Dump();
}
bool ShaderGraph::Load(const std::string& text, std::string& error) {
    *this = {}; Json j; if (!Json::Parse(text, j, error)) return false;
    fullscreen = j.Find("kind") && j.Find("kind")->StringOr("") == "fullscreen"; const Json *a = j.Find("nodes"), *b = j.Find("links");
    if (!a || a->type != Json::Array) { error = "this is not a shader graph"; return false; }
    for (auto& o : a->arr) {
        std::string type = o.Find("type") ? o.Find("type")->StringOr("") : ""; auto* t = FindGraphType(type);
        if (!t) { error = "unknown node '" + type + "'"; return false; }
        int id = ToInt(o.Find("id")); if (id <= 0 || Find(id)) { error = "two nodes have the same number"; return false; }
        auto num = [&](const char* k) { return o.Find(k) ? o.Find(k)->FloatOr(0) : 0; };
        GraphNode& n = Add(type, num("x"), num("y")); n.id = id; n.text.clear();
        if (auto* v = o.Find("inputs")) for (size_t i = 0; i < std::min(v->arr.size(), n.in.size()); i++) n.in[i] = ToVec(&v->arr[i], n.in[i]);
        n.value = ToVec(o.Find("value"), n.value); n.exposed = o.Find("exposed") && o.Find("exposed")->BoolOr(false); n.min = num("min"); n.max = num("max");
        if (auto* v = o.Find("name")) n.name = v->StringOr("");
        if (auto* v = o.Find("text")) n.text = v->StringOr("");
        n.plane = std::clamp(ToInt(o.Find("plane")), 0, 5);
    }
    nextId = 1; for (auto& n : nodes) nextId = std::max(nextId, n.id + 1);
    if (b) for (auto& v : b->arr) {
        if (v.arr.size() != 4) continue;
        GraphLink l{ ToInt(&v.arr[0]), ToInt(&v.arr[1]), ToInt(&v.arr[2]), ToInt(&v.arr[3]) }; auto *f = Find(l.from), *t = Find(l.to);
        if (!f || !t || l.output < 0 || l.input < 0 || l.output >= (int)FindGraphType(f->type)->out.size() || l.input >= (int)FindGraphType(t->type)->in.size()) continue;
        if (!Connect(l)) { error = "the nodes are connected in a loop"; return false; }
    }
    return true;
}

bool ShaderGraph::Hlsl(std::string& code, std::vector<int>& lineNodes, std::string& error, int& badNode, int preview) const {
    code.clear(); lineNodes.clear(); error.clear(); badNode = 0; std::string properties, body; std::vector<int> bodyNodes, propertyNodes;
    struct Done { int size; std::string var; }; std::map<int, Done> done; std::map<std::string, std::string> declared; int images = 0;
    auto line = [](std::string& to, std::vector<int>& of, const std::string& text, int node) { to += text + "\n"; of.insert(of.end(), 1 + std::count(text.begin(), text.end(), '\n'), node); };
    auto fail = [&](const GraphNode& n, const std::string& e) { error = e; badNode = n.id; return false; };
    auto widthOf = [&](const GraphLink& l) { auto& d = done[l.from]; int s = FindGraphType(Find(l.from)->type)->out[l.output].size; return s ? s : d.size; };
    std::function<bool(const GraphNode&)> emit = [&](const GraphNode& n) -> bool {
        if (done.count(n.id)) return true;
        auto& t = *FindGraphType(n.type); if (!(t.where & (fullscreen ? GraphType::Fullscreen : GraphType::Material))) return fail(n, std::string("the node '") + t.name + "' does not work in this kind of shader");
        for (size_t i = 0; i < t.in.size(); i++) if (auto* l = InputOf(n.id, (int)i)) if (!emit(*Find(l->from))) return false;
        Done d{ 1, "n" + std::to_string(n.id) };
        for (size_t i = 0; i < t.in.size(); i++) if (auto* l = InputOf(n.id, (int)i)) if (!t.in[i].size) d.size = std::max(d.size, widthOf(*l));
        std::string in[8], value;
        for (size_t i = 0; i < t.in.size(); i++) {
            int size = t.in[i].size ? t.in[i].size : d.size; auto* l = InputOf(n.id, (int)i); std::string fall = t.in[i].fallback ? t.in[i].fallback : "";
            if (l) in[i] = Fit("n" + std::to_string(l->from) + "_" + std::to_string(l->output), widthOf(*l), size);
            else if (fall == "@place") in[i] = Fit(fullscreen ? "s.uv" : "s.position", fullscreen ? 2 : 4, size);
            else if (!fall.empty()) in[i] = fall;
            else if (!t.in[i].size) in[i] = Fit(Num(n.in[i].x), 1, size);
            else { const float v[4] = { n.in[i].x, n.in[i].y, n.in[i].z, n.in[i].w }; in[i] = size == 1 ? "" : Type(size) + "("; for (int k = 0; k < size; k++) in[i] += (k ? ", " : "") + Num(v[k]); if (size > 1) in[i] += ")"; }
        }
        if (t.kind == GraphType::Code) value = n.text.empty() ? "0" : n.text;
        else if (t.kind == GraphType::Texture || (t.kind == GraphType::Value && (n.exposed || n.type == "Switch"))) {
            bool image = t.kind == GraphType::Texture; value = n.name.empty() ? (image ? "image" : "value") + std::to_string(n.id) : Identifier(n.name); std::string decl;
            auto list = [&] { return "(" + Num(n.value.x) + ", " + Num(n.value.y) + ", " + Num(n.value.z) + ", " + Num(n.value.w) + ")"; }; auto plain = [](std::string s) { s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '('; }), s.end()); s.erase(std::remove(s.begin(), s.end(), ')'), s.end()); return s; };
            if (image) decl = "property texture " + value + (n.text.empty() ? ";" : " = \"" + n.text + "\";");
            else if (n.type == "Number") decl = "property float " + value + " = " + plain(Num(n.value.x)) + (n.min < n.max ? " range(" + plain(Num(n.min)) + ", " + plain(Num(n.max)) + ")" : "") + ";";
            else if (n.type == "Switch") decl = "property bool " + value + " = " + (n.value.x > 0.5f ? "true" : "false") + ";";
            else decl = std::string("property ") + (n.type == "Color" ? "color " : "vector ") + value + " = (" + plain(list()) + ");";
            auto it = declared.find(value);
            if (it == declared.end()) { if (image && ++images > 4) return fail(n, "a shader can have up to 4 images"); declared[value] = decl; line(properties, propertyNodes, decl, n.id); }
            else if (it->second.substr(0, it->second.find('=')) != decl.substr(0, decl.find('=')) && image) return fail(n, "another node with a different value is also called '" + value + "'");
            else if (it->second != decl) return fail(n, "another node called '" + value + "' has different settings. Rename one, or make them equal to share the value.");
        } else if (n.type == "Number") value = Num(n.value.x);
        else if (n.type == "Color") value = "float4(" + (fullscreen ? std::string() : std::string("ToLinear(")) + "float3(" + Num(n.value.x) + ", " + Num(n.value.y) + ", " + Num(n.value.z) + ")" + (fullscreen ? "" : ")") + ", " + Num(n.value.w) + ")";
        else if (t.kind == GraphType::Value) value = "float4(" + Num(n.value.x) + ", " + Num(n.value.y) + ", " + Num(n.value.z) + ", " + Num(n.value.w) + ")";
        auto fill = [&](const char* text) {
            std::string r;
            for (const char* c = text; *c; c++) {
                if (*c != '$') { r += *c; continue; }
                c++; if (*c >= 'a' && *c <= 'f') r += in[*c - 'a']; else if (*c == 'v') r += d.var; else if (*c == 'T') r += Type(d.size); else if (*c == 'p') r += value;
                else if (*c == 'i') r += "xxxyyz"[n.plane]; else if (*c == 'j') r += "yzwzww"[n.plane];
            }
            return r;
        };
        if (*t.setup) line(body, bodyNodes, "    " + fill(t.setup), n.id);
        for (size_t o = 0; o < t.out.size(); o++) line(body, bodyNodes, "    " + Type(t.out[o].size ? t.out[o].size : d.size) + " " + d.var + "_" + std::to_string(o) + " = " + fill(t.out[o].code) + ";", n.id);
        if (t.kind == GraphType::Output && !preview) {
            static const char* fields[] = { "color", "emission", "opacity", "roughness", "specular", "normal", "unlit" };
            for (size_t i = 0; i < t.in.size(); i++) if (InputOf(n.id, (int)i)) line(body, bodyNodes, "    " + (fullscreen ? std::string("result") : std::string("s.") + fields[i]) + " = " + (i == 5 ? "normalize(" + in[i] + " + 1e-6)" : in[i]) + ";", n.id);
        }
        done[n.id] = d; return true;
    };
    const GraphNode* target = preview ? Find(preview) : nullptr; const char* output = fullscreen ? "Screen Output" : "Material Output";
    if (!target) { preview = 0; int count = 0; for (auto& n : nodes) if (n.type == output) { count++; target = &n; if (count > 1) return fail(n, "a graph can only have one output"); } }
    if (!target) { error = std::string("add a node '") + output + "'"; return false; }
    if (!emit(*target)) return false;
    auto& t = *FindGraphType(target->type);
    if (preview && !t.out.empty()) {
        int size = t.out[0].size ? t.out[0].size : done[preview].size; std::string v = Fit("n" + std::to_string(preview) + "_0", size, 3);
        line(body, bodyNodes, fullscreen ? "    result = " + v + ";" : "    s.color = 0; s.unlit = 1; s.emission = " + v + ";", preview);
    }
    code = properties; lineNodes = propertyNodes;
    line(code, lineNodes, fullscreen ? "float3 fullscreen(ScreenInfo s)\n{\n    float3 result = s.color;" : "void surface(inout SurfaceInfo s)\n{", 0);
    code += body; lineNodes.insert(lineNodes.end(), bodyNodes.begin(), bodyNodes.end());
    line(code, lineNodes, fullscreen ? "    return result;\n}" : "}", 0);
    return true;
}
