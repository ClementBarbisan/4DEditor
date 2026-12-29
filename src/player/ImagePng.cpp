// Reads the PNG files that a build for the Quest or the web contains. Every image was converted while building, so only
// 8-bit colour with or without transparency is needed.
#include "../engine/Image.h"
#include "../engine/Inflate.h"
#include "../engine/Scene.h"
#include <cstdlib>
#include <cstring>

bool LoadImageFile(const std::string& path, Image& im, int) {
    std::string f; if (!ReadTextFile(path, f) || f.size() < 33 || memcmp(f.data(), "\x89PNG\r\n\x1a\n", 8)) return false;
    auto big = [&](size_t at) { return (uint32_t)(uint8_t)f[at] << 24 | (uint32_t)(uint8_t)f[at + 1] << 16 | (uint32_t)(uint8_t)f[at + 2] << 8 | (uint8_t)f[at + 3]; };
    uint32_t w = big(16), h = big(20); int kind = f[25]; if (!w || !h || w > 8192 || h > 8192 || f[24] != 8 || (kind != 2 && kind != 6) || f[28]) return false; const size_t bpp = kind == 6 ? 4 : 3, row = w * bpp;
    std::vector<uint8_t> packed, raw; for (size_t p = 8; p + 12 <= f.size();) { uint32_t n = big(p); if (n > f.size() - p - 12) return false; if (!memcmp(&f[p + 4], "IDAT", 4)) packed.insert(packed.end(), f.begin() + p + 8, f.begin() + p + 8 + n); p += n + 12; }
    if (!Inflate(packed.data(), packed.size(), raw, (row + 1) * h)) return false; im.width = (int)w; im.height = (int)h; im.rgba.resize((size_t)w * h * 4); std::vector<uint8_t> before(row), now(row);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t* s = &raw[y * (row + 1)]; int filter = *s++;
        for (size_t i = 0; i < row; i++) { int a = i >= bpp ? now[i - bpp] : 0, b = before[i], c = i >= bpp ? before[i - bpp] : 0, add = 0; if (filter == 1) add = a; else if (filter == 2) add = b; else if (filter == 3) add = (a + b) / 2; else if (filter == 4) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; } now[i] = (uint8_t)(s[i] + add); }
        for (uint32_t x = 0; x < w; x++) { uint8_t* o = &im.rgba[((size_t)y * w + x) * 4]; o[0] = now[x * bpp]; o[1] = now[x * bpp + 1]; o[2] = now[x * bpp + 2]; o[3] = bpp == 4 ? now[x * bpp + 3] : 255; } before.swap(now);
    }
    return true;
}
bool SavePngFile(const std::string&, const Image&) { return false; }
