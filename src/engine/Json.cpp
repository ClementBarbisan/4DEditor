#include "Json.h"
#include <cstdlib>
#include <charconv>
#include <cmath>
#include <cstdio>

static void WriteString(const std::string& s, std::string& o) {
    o += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n";
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    o += '"';
}

static void Write(const Json& j, std::string& o, int indent) {
    auto line = [&](int n) { o += '\n'; o.append(n * 2, ' '); };
    switch (j.type) {
    case Json::Null: o += "null"; break;
    case Json::Bool: o += j.num != 0 ? "true" : "false"; break;
    case Json::Number: {
        if (!std::isfinite(j.num)) { o += '0'; break; }
        char b[64];
        float f = (float)j.num;  // shortest text that round-trips; integers beyond float range keep full precision
        auto r = (double)f == j.num ? std::to_chars(b, b + sizeof b, f) : std::to_chars(b, b + sizeof b, j.num);
        o.append(b, r.ptr);
        break;
    }
    case Json::String: WriteString(j.str, o); break;
    case Json::Array: {
        bool flat = true;
        for (auto& v : j.arr) flat &= v.type != Json::Object && v.type != Json::Array;
        o += '[';
        for (size_t i = 0; i < j.arr.size(); i++) {
            if (i) o += flat ? ", " : ",";
            if (!flat) line(indent + 1);
            Write(j.arr[i], o, indent + 1);
        }
        if (!flat) line(indent);
        o += ']';
        break;
    }
    case Json::Object:
        o += '{';
        for (size_t i = 0; i < j.obj.size(); i++) {
            if (i) o += ',';
            line(indent + 1);
            WriteString(j.obj[i].first, o); o += ": ";
            Write(j.obj[i].second, o, indent + 1);
        }
        if (!j.obj.empty()) line(indent);
        o += '}';
        break;
    }
}
std::string Json::Dump() const { std::string o; Write(*this, o, 0); return o; }

namespace {
struct Parser {
    const char* p; const char* end; const char* begin; std::string err; int depth = 0;
    bool Fail(const char* m) { if (err.empty()) err = std::string(m) + " at byte " + std::to_string(p - begin); return false; }
    void Ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool Lit(const char* s) { const char* q = p; while (*s) if (q >= end || *q++ != *s++) return Fail("bad literal"); p = q; return true; }
    bool Str(std::string& s) {
        if (p >= end || *p != '"') return Fail("expected string");
        for (p++; p < end && *p != '"'; p++) {
            if (*p != '\\') { s += *p; continue; }
            if (++p >= end) break;
            switch (*p) {
            case 'n': s += '\n'; break; case 't': s += '\t'; break; case 'r': s += '\r'; break;
            case 'b': s += '\b'; break; case 'f': s += '\f'; break;
            case 'u': {
                unsigned c = 0;
                if (end - p < 5 || std::from_chars(p + 1, p + 5, c, 16).ptr != p + 5) return Fail("bad \\u escape");
                p += 4;
                if (c < 0x80) s += (char)c;
                else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
                else { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | ((c >> 6) & 63)); s += (char)(0x80 | (c & 63)); }
                break;
            }
            default: s += *p;
            }
        }
        if (p >= end) return Fail("unterminated string");
        p++;
        return true;
    }
    bool Value(Json& j) {
        if (++depth > 200) return Fail("nested too deeply");
        bool ok = ValueInner(j);
        depth--;
        return ok;
    }
    bool ValueInner(Json& j) {
        Ws();
        if (p >= end) return Fail("unexpected end");
        if (*p == '{') {
            j = Json::MakeObject(); p++; Ws();
            if (p < end && *p == '}') { p++; return true; }
            for (;;) {
                std::string k; Json v;
                Ws(); if (!Str(k)) return false;
                Ws(); if (p >= end || *p++ != ':') return Fail("expected ':'");
                if (!Value(v)) return false;
                j.Set(k, std::move(v));
                Ws(); if (p >= end) return Fail("unterminated object");
                if (*p == ',') { p++; continue; }
                if (*p == '}') { p++; return true; }
                return Fail("expected ',' or '}'");
            }
        }
        if (*p == '[') {
            j = Json::MakeArray(); p++; Ws();
            if (p < end && *p == ']') { p++; return true; }
            for (;;) {
                j.arr.emplace_back();
                if (!Value(j.arr.back())) return false;
                Ws(); if (p >= end) return Fail("unterminated array");
                if (*p == ',') { p++; continue; }
                if (*p == ']') { p++; return true; }
                return Fail("expected ',' or ']'");
            }
        }
        if (*p == '"') { j = Json(""); return Str(j.str); }
        if (*p == 't') { j = Json(true); return Lit("true"); }
        if (*p == 'f') { j = Json(false); return Lit("false"); }
        if (*p == 'n') { j = Json(); return Lit("null"); }
        double d = 0;
#ifdef _WIN32
        auto r = std::from_chars(p, end, d);
        if (r.ec != std::errc()) return Fail("unexpected character");
        p = r.ptr;
#else                                           // no from_chars for numbers with a fraction there; the text ends with a zero
        char* stop = nullptr; if (*p != '-' && (*p < '0' || *p > '9')) return Fail("unexpected character");
        d = strtod(p, &stop); if (stop == p) return Fail("unexpected character"); p = stop;
#endif
        j = Json(d);
        return true;
    }
};
}
bool Json::Parse(const std::string& text, Json& out, std::string& error) {
    Parser ps{ text.data(), text.data() + text.size(), text.data() };
    bool ok = ps.Value(out);
    if (ok) { ps.Ws(); if (ps.p != ps.end) ok = ps.Fail("trailing data"); }
    error = ps.err;
    return ok;
}
