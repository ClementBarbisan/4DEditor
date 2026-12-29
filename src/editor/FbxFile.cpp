#include "FbxFile.h"
#include "../engine/Inflate.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

const std::vector<double>& FbxNode::List(const char* n) const { static const std::vector<double> none; auto* k = Find(n); return k && !k->values.empty() ? k->values[0].list : none; }
std::string FbxNode::Label() const {           // "Hips\0\1Model" in binary files, "Model::Hips" in text
    std::string s = Text(1); if (const size_t z = s.find('\0'); z != std::string::npos) return s.substr(0, z); const size_t c = s.find("::"); return c == std::string::npos ? s : s.substr(c + 2);
}

namespace {
constexpr int kDeepest = 64;
struct Binary {
    const std::string& d; bool wide; std::string& error;
    template <class T> T Get(size_t at) const { T v; memcpy(&v, d.data() + at, sizeof v); return v; }
    bool Fail(const char* why) { error = why; return false; }
    // Reads the nodes from `at` to `end`, which stops at an empty one.
    bool Nodes(size_t at, size_t end, std::vector<FbxNode>& out, int depth) {
        const size_t head = wide ? 25 : 13; if (depth > kDeepest) return Fail("its parts are nested too deeply");
        while (at + head <= end) {
            const uint64_t stop = wide ? Get<uint64_t>(at) : Get<uint32_t>(at), count = wide ? Get<uint64_t>(at + 8) : Get<uint32_t>(at + 4), bytes = wide ? Get<uint64_t>(at + 16) : Get<uint32_t>(at + 8); const size_t name = (uint8_t)d[at + head - 1];
            if (!stop) return true; const size_t first = at + head + name; if (stop > end || stop <= at || first > stop || bytes > stop - first) return Fail("the file is damaged or cut off");
            FbxNode n; n.name = d.substr(at + head, name); size_t p = first; const size_t last = first + (size_t)bytes; for (uint64_t i = 0; i < count; i++) if (!Value(p, last, n)) return false;
            if (!Nodes(last, (size_t)stop, n.kids, depth + 1)) return false; out.push_back(std::move(n)); at = (size_t)stop;
        }
        return true;
    }
    bool Value(size_t& p, size_t end, FbxNode& n) {
        auto room = [&](size_t k) { return k <= end - p; }; if (!room(1)) return Fail("the file is damaged"); const char type = d[p++]; FbxNode::Value v;
        auto one = [&](auto x) { if (!room(sizeof x)) return false; x = Get<decltype(x)>(p); p += sizeof x; v.num = (double)x; v.whole = std::isfinite(v.num) ? (int64_t)x : 0; return true; }; bool ok = true;
        if (type == 'Y') ok = one(int16_t()); else if (type == 'C' || type == 'B') ok = one(uint8_t()); else if (type == 'I') ok = one(int32_t()); else if (type == 'F') ok = one(float()); else if (type == 'D') ok = one(double()); else if (type == 'L') ok = one(int64_t());
        else if (type == 'S' || type == 'R') { if (!room(4)) return Fail("the file is damaged"); const uint32_t k = Get<uint32_t>(p); p += 4; if (!room(k)) return Fail("the file is damaged"); v.text = d.substr(p, k); p += k; }
        else if (type == 'f' || type == 'd' || type == 'l' || type == 'i' || type == 'b' || type == 'c') {
            if (!room(12)) return Fail("the file is damaged"); const uint32_t k = Get<uint32_t>(p), packed = Get<uint32_t>(p + 4), bytes = Get<uint32_t>(p + 8); p += 12; const size_t unit = type == 'd' || type == 'l' ? 8 : type == 'b' || type == 'c' ? 1 : 4, size = k * unit; if (!room(bytes)) return Fail("the file is damaged");
            std::vector<uint8_t> raw; const uint8_t* from = (const uint8_t*)d.data() + p; if (packed) { if (size > (size_t)bytes * 1100 || (size && !Inflate(from, bytes, raw, size))) return Fail("its packed numbers are damaged"); from = raw.data(); } else if (size > bytes) return Fail("the file is damaged"); p += bytes;
            v.list.resize(k); for (uint32_t i = 0; i < k; i++) { const uint8_t* q = from + i * unit; if (type == 'd') { double x; memcpy(&x, q, 8); v.list[i] = x; } else if (type == 'f') { float x; memcpy(&x, q, 4); v.list[i] = x; } else if (type == 'l') { int64_t x; memcpy(&x, q, 8); v.list[i] = (double)x; } else if (type == 'i') { int32_t x; memcpy(&x, q, 4); v.list[i] = x; } else v.list[i] = *q; }
        } else return Fail("it contains a kind of value that is not known");
        if (!ok) return Fail("the file is damaged"); n.values.push_back(std::move(v)); return true;
    }
};
struct Text {
    const std::string& d; std::string& error; size_t p = 0;
    bool Fail(const std::string& why) { size_t line = 1; for (size_t i = 0; i < p && i < d.size(); i++) line += d[i] == '\n'; error = why + " in line " + std::to_string(line); return false; }
    void Skip(bool lines) { while (p < d.size()) { const char c = d[p]; if (c == ';') while (p < d.size() && d[p] != '\n') p++; else if (c == ' ' || c == '\t' || c == '\r' || (lines && c == '\n')) p++; else break; } }
    bool At(char c) const { return p < d.size() && d[p] == c; }
    bool Nodes(std::vector<FbxNode>& out, int depth) {
        if (depth > kDeepest) return Fail("its parts are nested too deeply");
        for (;;) {
            Skip(true); if (p >= d.size()) return depth == 0 || Fail("the file is cut off"); if (At('}')) { p++; return depth > 0 || Fail("there is a bracket too many"); }
            FbxNode n; while (p < d.size() && d[p] != ':' && d[p] != '\n') n.name += d[p++]; if (!At(':')) return Fail("a name without a colon"); p++;
            for (bool more = true; more;) {
                Skip(false); if (At(',')) { p++; Skip(true); } if (p >= d.size() || At('\n') || At('}') || At('{')) break;
                if (!Value(n)) return false; Skip(false); more = At(',');
            }
            Skip(false); if (At('{')) { p++; if (!Nodes(n.kids, depth + 1)) return false; } out.push_back(std::move(n));
        }
    }
    bool Value(FbxNode& n) {
        FbxNode::Value v;
        if (At('"')) { const size_t e = d.find('"', ++p); if (e == std::string::npos) return Fail("a text without an end"); v.text = d.substr(p, e - p); p = e + 1; for (size_t q; (q = v.text.find("&quot;")) != std::string::npos;) v.text.replace(q, 6, "\""); }
        else if (At('*')) {                    // *3 { a: 1,2,3 }
            while (p < d.size() && d[p] != '{' && d[p] != '\n') p++; if (!At('{')) return Fail("a list without its numbers"); p++; Skip(true); if (At('a')) { p++; Skip(false); if (At(':')) p++; }
            for (;;) { Skip(true); if (At(',')) { p++; continue; } if (At('}')) { p++; break; } const char* from = d.c_str() + p; char* to; const double x = strtod(from, &to); if (to == from) return Fail("something in a list that is no number"); v.list.push_back(x); p += to - from; }
        } else {
            const char* from = d.c_str() + p; char* to; v.num = strtod(from, &to);
            if (to != from) { v.whole = strtoll(from, nullptr, 10); p += to - from; } else { while (p < d.size() && d[p] != ',' && d[p] != '\n' && d[p] != '{' && d[p] != '\r' && d[p] != ' ') v.text += d[p++]; if (v.text.empty()) return Fail("a value that is not known"); v.num = v.text == "T" || v.text == "Y"; v.whole = (int64_t)v.num; }
        }
        n.values.push_back(std::move(v)); return true;
    }
};
}

bool ReadFbxFile(const std::string& data, FbxNode& root, int& version, std::string& error) {
    version = 0;
    if (data.size() > 27 && !data.compare(0, 18, "Kaydara FBX Binary")) { uint32_t v; memcpy(&v, &data[23], 4); version = (int)v; Binary b{ data, v >= 7500, error }; if (v >= 7000 && !b.Nodes(27, data.size(), root.kids, 0)) return false; }
    else { if (data.find("FBXHeaderExtension") == std::string::npos) { error = "it is no FBX file"; return false; } Text t{ data, error }; if (!t.Nodes(root.kids, 0)) return false; if (auto* h = root.Find("FBXHeaderExtension")) if (auto* v = h->Find("FBXVersion")) version = (int)v->Whole(0); }
    if (version < 7000) { error = "it was written in an old form of FBX (" + std::to_string(version / 1000) + "." + std::to_string(version / 100 % 10) + "). Export it again as FBX 7.4 or newer"; return false; } return true;
}
