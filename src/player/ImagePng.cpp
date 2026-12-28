// Reads the PNG files that a build for the Quest or the web contains. Every image was converted while building, so only
// 8-bit colour with or without transparency is needed.
#include "../engine/Image.h"
#include "../engine/Scene.h"
#include <cstdlib>
#include <cstring>

namespace {
struct Bits {
    const uint8_t* p; const uint8_t* end; uint32_t hold = 0; int n = 0; bool bad = false;
    int Get(int k) { while (n < k) { if (p >= end) { bad = true; return 0; } hold |= (uint32_t)*p++ << n; n += 8; } int r = (int)(hold & ((1u << k) - 1)); hold >>= k; n -= k; return r; }
};
struct Huffman {
    uint16_t count[16] = {}, symbol[288] = {};
    void Build(const uint8_t* len, int n) { memset(count, 0, sizeof count); for (int i = 0; i < n; i++) count[len[i]]++; count[0] = 0; uint16_t at[16] = {}; for (int i = 1; i < 15; i++) at[i + 1] = at[i] + count[i]; for (int i = 0; i < n; i++) if (len[i]) symbol[at[len[i]]++] = (uint16_t)i; }
    int Read(Bits& b) const { int code = 0, first = 0, index = 0; for (int l = 1; l < 16; l++) { code |= b.Get(1); int c = count[l]; if (b.bad) return -1; if (code - c < first) return symbol[index + (code - first)]; index += c; first = (first + c) << 1; code <<= 1; } return -1; }
};
bool Inflate(const std::vector<uint8_t>& in, std::vector<uint8_t>& out, size_t expected) {
    if (in.size() < 6) return false; Bits b{ in.data() + 2, in.data() + in.size() }; out.reserve(expected); bool last = false;
    static const uint16_t base[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 }, far[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t extra[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 }, farExtra[] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    while (!last && !b.bad) {
        last = b.Get(1); int type = b.Get(2); Huffman lit, dist; uint8_t len[320] = {};
        if (type == 0) { b.hold = 0; b.n = 0; if (b.end - b.p < 4) return false; size_t n = b.p[0] | b.p[1] << 8; b.p += 4; if ((size_t)(b.end - b.p) < n || out.size() + n > expected) return false; out.insert(out.end(), b.p, b.p + n); b.p += n; continue; }
        if (type == 1) { for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; lit.Build(len, 288); for (int i = 0; i < 30; i++) len[i] = 5; dist.Build(len, 30); }
        else if (type == 2) {
            int nl = b.Get(5) + 257, nd = b.Get(5) + 1, nc = b.Get(4) + 4; static const uint8_t order[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 }; if (nl > 286 || nd > 30) return false; for (int i = 0; i < nc; i++) len[order[i]] = (uint8_t)b.Get(3); Huffman code; code.Build(len, 19); memset(len, 0, sizeof len);
            for (int i = 0; i < nl + nd;) { int s = code.Read(b); if (s < 0) return false; if (s < 16) { len[i++] = (uint8_t)s; continue; } int prev = 0, k; if (s == 16) { if (!i) return false; prev = len[i - 1]; k = 3 + b.Get(2); } else k = s == 17 ? 3 + b.Get(3) : 11 + b.Get(7); if (i + k > nl + nd) return false; while (k--) len[i++] = (uint8_t)prev; }
            lit.Build(len, nl); dist.Build(len + nl, nd);
        } else return false;
        for (;;) {
            int s = lit.Read(b); if (s < 0) return false; if (s == 256) break; if (s < 256) { if (out.size() >= expected) return false; out.push_back((uint8_t)s); continue; }
            s -= 257; if (s >= 29) return false; int n = base[s] + b.Get(extra[s]), d = dist.Read(b); if (d < 0 || d >= 30) return false; size_t back = far[d] + (size_t)b.Get(farExtra[d]); if (back > out.size() || out.size() + n > expected) return false; for (int i = 0; i < n; i++) out.push_back(out[out.size() - back]);
        }
    }
    return !b.bad && out.size() == expected;
}
}
bool LoadImageFile(const std::string& path, Image& im, int) {
    std::string f; if (!ReadTextFile(path, f) || f.size() < 33 || memcmp(f.data(), "\x89PNG\r\n\x1a\n", 8)) return false;
    auto big = [&](size_t at) { return (uint32_t)(uint8_t)f[at] << 24 | (uint32_t)(uint8_t)f[at + 1] << 16 | (uint32_t)(uint8_t)f[at + 2] << 8 | (uint8_t)f[at + 3]; };
    uint32_t w = big(16), h = big(20); int kind = f[25]; if (!w || !h || w > 8192 || h > 8192 || f[24] != 8 || (kind != 2 && kind != 6) || f[28]) return false; const size_t bpp = kind == 6 ? 4 : 3, row = w * bpp;
    std::vector<uint8_t> packed, raw; for (size_t p = 8; p + 12 <= f.size();) { uint32_t n = big(p); if (n > f.size() - p - 12) return false; if (!memcmp(&f[p + 4], "IDAT", 4)) packed.insert(packed.end(), f.begin() + p + 8, f.begin() + p + 8 + n); p += n + 12; }
    if (!Inflate(packed, raw, (row + 1) * h)) return false; im.width = (int)w; im.height = (int)h; im.rgba.resize((size_t)w * h * 4); std::vector<uint8_t> before(row), now(row);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t* s = &raw[y * (row + 1)]; int filter = *s++;
        for (size_t i = 0; i < row; i++) { int a = i >= bpp ? now[i - bpp] : 0, b = before[i], c = i >= bpp ? before[i - bpp] : 0, add = 0; if (filter == 1) add = a; else if (filter == 2) add = b; else if (filter == 3) add = (a + b) / 2; else if (filter == 4) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; } now[i] = (uint8_t)(s[i] + add); }
        for (uint32_t x = 0; x < w; x++) { uint8_t* o = &im.rgba[((size_t)y * w + x) * 4]; o[0] = now[x * bpp]; o[1] = now[x * bpp + 1]; o[2] = now[x * bpp + 2]; o[3] = bpp == 4 ? now[x * bpp + 3] : 255; } before.swap(now);
    }
    return true;
}
bool SavePngFile(const std::string&, const Image&) { return false; }
