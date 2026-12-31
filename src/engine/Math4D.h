// 4D linear algebra. Column vectors, row-major storage: v' = M * v.
// World space is left-handed and y-up like Unity, plus a fourth axis W ("ana" is +W, "kata" is -W).
#pragma once
#include <algorithm>
#include <cmath>

constexpr float kPi = 3.14159265358979f;
constexpr float kDeg = kPi / 180.0f;

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    Vec4() = default;
    Vec4(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
    Vec4 operator+(const Vec4& b) const { return { x + b.x, y + b.y, z + b.z, w + b.w }; }
    Vec4 operator-(const Vec4& b) const { return { x - b.x, y - b.y, z - b.z, w - b.w }; }
    Vec4 operator*(const Vec4& b) const { return { x * b.x, y * b.y, z * b.z, w * b.w }; }
    Vec4 operator*(float s) const { return { x * s, y * s, z * s, w * s }; }
    Vec4 operator/(float s) const { return *this * (1.0f / s); }
    Vec4 operator-() const { return { -x, -y, -z, -w }; }
    Vec4& operator+=(const Vec4& b) { return *this = *this + b; }
    Vec4& operator-=(const Vec4& b) { return *this = *this - b; }
    Vec4& operator*=(float s) { return *this = *this * s; }
    // The rotation of something that points this way with its top, or with its front: SpawnPrefab(sparks, hit.point, hit.normal.AsUp()). The length does not matter.
    struct Mat4 AsUp() const; struct Mat4 AsForward() const;
};
inline Vec4 operator*(float s, const Vec4& v) { return v * s; }
inline float Dot(const Vec4& a, const Vec4& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline float Length(const Vec4& v) { return std::sqrt(Dot(v, v)); }
inline Vec4 Normalize(const Vec4& v) { float l = Length(v); return l > 1e-12f ? v / l : Vec4(); }
inline Vec4 Lerp(const Vec4& a, const Vec4& b, float t) { return a + (b - a) * t; }
inline Vec4 Axis(int i) { Vec4 v; v[i] = 1; return v; }

// The 4D "cross product" takes three vectors and returns one orthogonal to all of them.
inline Vec4 Cross(const Vec4& a, const Vec4& b, const Vec4& c) {
    auto det = [&](int i, int j, int k) {
        return a[i] * (b[j] * c[k] - b[k] * c[j]) - a[j] * (b[i] * c[k] - b[k] * c[i]) + a[k] * (b[i] * c[j] - b[j] * c[i]);
    };
    return { det(1, 2, 3), -det(0, 2, 3), det(0, 1, 3), -det(0, 1, 2) };
}

struct Mat4 {
    float m[4][4] = { {1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1} };
    float* operator[](int r) { return m[r]; }
    const float* operator[](int r) const { return m[r]; }
    Vec4 Col(int c) const { return { m[0][c], m[1][c], m[2][c], m[3][c] }; }
    void SetCol(int c, const Vec4& v) { for (int r = 0; r < 4; r++) m[r][c] = v[r]; }
};
inline Vec4 operator*(const Mat4& a, const Vec4& v) {
    Vec4 r;
    for (int i = 0; i < 4; i++) r[i] = a[i][0] * v.x + a[i][1] * v.y + a[i][2] * v.z + a[i][3] * v.w;
    return r;
}
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        r[i][j] = 0;
        for (int k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j];
    }
    return r;
}
inline Mat4 Transpose(const Mat4& a) {
    Mat4 r;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[i][j] = a[j][i];
    return r;
}
inline Mat4 Diagonal(const Vec4& s) { Mat4 r; for (int i = 0; i < 4; i++) r[i][i] = s[i]; return r; }

// Gauss-Jordan inverse. Returns identity for singular input (e.g. an object scaled to zero).
inline Mat4 Inverse(Mat4 a) {
    Mat4 inv;
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (std::fabs(a[p][c]) < 1e-12f) return Mat4();
        for (int k = 0; k < 4; k++) { std::swap(a[c][k], a[p][k]); std::swap(inv[c][k], inv[p][k]); }
        float d = 1.0f / a[c][c];
        for (int k = 0; k < 4; k++) { a[c][k] *= d; inv[c][k] *= d; }
        for (int r = 0; r < 4; r++) if (r != c) {
            float f = a[r][c];
            for (int k = 0; k < 4; k++) { a[r][k] -= f * a[c][k]; inv[r][k] -= f * inv[c][k]; }
        }
    }
    return inv;
}

inline Mat4 Orthonormalize(const Mat4& a) {
    Mat4 r;
    for (int c = 0; c < 4; c++) {
        Vec4 v = a.Col(c);
        for (int k = 0; k < c; k++) v -= r.Col(k) * Dot(v, r.Col(k));
        r.SetCol(c, Normalize(v));
    }
    return r;
}

// Rotation in 4D happens in a plane, not around an axis. This turns a towards b (a, b orthonormal).
inline Mat4 RotatePlane(const Vec4& a, const Vec4& b, float angle) {
    float c = std::cos(angle) - 1, s = std::sin(angle);
    Mat4 r;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
        r[i][j] += c * (a[i] * a[j] + b[i] * b[j]) + s * (b[i] * a[j] - a[i] * b[j]);
    return r;
}

// The shortest turn that brings one direction onto another. Nothing turns if one of them has no length.
inline Mat4 RotateTowards(const Vec4& from, const Vec4& to) {
    const Vec4 a = Normalize(from), b = Normalize(to); if (Dot(a, a) < 0.5f || Dot(b, b) < 0.5f) return Mat4();
    const float c = Dot(a, b); Vec4 side = b - a * c; const float s = Length(side);
    if (s < 1e-6f) {                        // the same, or right behind: then any side will do
        if (c > 0) return Mat4(); side = std::fabs(a.x) < 0.9f ? Axis(0) : Axis(1); side = side - a * Dot(a, side);
    }
    return RotatePlane(a, Normalize(side), std::atan2(s, c));
}
inline Mat4 Vec4::AsUp() const { return RotateTowards(Axis(1), *this); }
inline Mat4 Vec4::AsForward() const {       // first around, then up or down, so that it does not tilt to a side
    const Vec4 d = Normalize(*this), flat(d.x, 0, d.z, d.w); if (Length(flat) < 1e-5f) return RotateTowards(Axis(2), d);
    return RotateTowards(flat, d) * RotateTowards(Axis(2), flat);
}

// The six rotation planes of 4D space.
enum Plane { XY, XZ, YZ, XW, YW, ZW };
constexpr int kPlaneAxes[6][2] = { {0,1},{0,2},{1,2},{0,3},{1,3},{2,3} };
constexpr const char* kPlaneNames[6] = { "XY", "XZ", "YZ", "XW", "YW", "ZW" };
inline Mat4 RotatePlane(int plane, float angle) { return RotatePlane(Axis(kPlaneAxes[plane][0]), Axis(kPlaneAxes[plane][1]), angle); }

struct Angles6 { float a[6] = {}; };  // degrees, indexed by Plane

inline Mat4 FromAngles(const Angles6& e) {
    static const int order[6] = { XW, YW, ZW, XZ, YZ, XY };
    Mat4 r;
    for (int p : order) r = r * RotatePlane(p, e.a[p] * kDeg);
    return r;
}
// Inverse of FromAngles: first peel off the part that moves W, then the remaining 3D rotation.
inline Angles6 ToAngles(const Mat4& r) {
    Angles6 e;
    Vec4 w = r.Col(3);
    e.a[ZW] = std::atan2(-w.z, std::sqrt(w.x * w.x + w.y * w.y + w.w * w.w)) / kDeg;
    e.a[YW] = std::atan2(-w.y, std::sqrt(w.x * w.x + w.w * w.w)) / kDeg;
    e.a[XW] = std::atan2(-w.x, w.w) / kDeg;
    Mat4 b = Transpose(RotatePlane(XW, e.a[XW] * kDeg) * RotatePlane(YW, e.a[YW] * kDeg) * RotatePlane(ZW, e.a[ZW] * kDeg)) * r;
    Vec4 z = b.Col(2);
    e.a[YZ] = std::atan2(-z.y, std::sqrt(z.x * z.x + z.z * z.z)) / kDeg;
    e.a[XZ] = std::atan2(-z.x, z.z) / kDeg;
    Mat4 c = Transpose(RotatePlane(XZ, e.a[XZ] * kDeg) * RotatePlane(YZ, e.a[YZ] * kDeg)) * b;
    e.a[XY] = std::atan2(c[1][0], c[0][0]) / kDeg;
    for (float& a : e.a) if (std::fabs(a) < 1e-4f) a = 0;   // no "-0.0" in the inspector or in files
    return e;
}

// Bivector: oriented plane element. Angular velocity, torque and angular momentum are bivectors in 4D.
struct Bivec {
    float b[6] = {};
    Bivec operator+(const Bivec& o) const { Bivec r; for (int i = 0; i < 6; i++) r.b[i] = b[i] + o.b[i]; return r; }
    Bivec operator*(float s) const { Bivec r; for (int i = 0; i < 6; i++) r.b[i] = b[i] * s; return r; }
};
inline float Dot(const Bivec& a, const Bivec& b) { float s = 0; for (int i = 0; i < 6; i++) s += a.b[i] * b.b[i]; return s; }
inline Bivec Wedge(const Vec4& a, const Vec4& b) {
    Bivec r;
    for (int p = 0; p < 6; p++) { int i = kPlaneAxes[p][0], j = kPlaneAxes[p][1]; r.b[p] = a[i] * b[j] - a[j] * b[i]; }
    return r;
}
inline Mat4 ToMatrix(const Bivec& v) {  // matrix M with M*r = velocity of point r under angular velocity v
    Mat4 m;
    for (int i = 0; i < 4; i++) m[i][i] = 0;
    for (int p = 0; p < 6; p++) { int i = kPlaneAxes[p][0], j = kPlaneAxes[p][1]; m[j][i] = v.b[p]; m[i][j] = -v.b[p]; }
    return m;
}
inline Bivec FromMatrix(const Mat4& m) { Bivec r; for (int p = 0; p < 6; p++) r.b[p] = m[kPlaneAxes[p][1]][kPlaneAxes[p][0]]; return r; }
inline Vec4 PointVelocity(const Bivec& v, const Vec4& r) {
    Vec4 o;
    for (int p = 0; p < 6; p++) { int i = kPlaneAxes[p][0], j = kPlaneAxes[p][1]; o[j] += v.b[p] * r[i]; o[i] -= v.b[p] * r[j]; }
    return o;
}

struct Affine4 {
    Mat4 m; Vec4 t;
    Vec4 Point(const Vec4& p) const { return m * p + t; }
};
inline Affine4 operator*(const Affine4& a, const Affine4& b) { return { a.m * b.m, a.m * b.t + a.t }; }
inline Affine4 Inverse(const Affine4& a) { Mat4 i = Inverse(a.m); return { i, -(i * a.t) }; }

// A 4D camera. It sees only the 3D hyperplane through `pos` spanned by right/up/forward;
// the fourth basis column (ana) is the direction it cannot see.
struct Camera4 {
    Vec4 pos;
    Mat4 basis;  // columns: right, up, forward, ana
    float fovY = 60 * kDeg, nearZ = 0.05f, farZ = 400.0f;
    float tanX = 0, tanY = 0, shiftX = 0, shiftY = 0;     // VR: half extents of the view and where its middle is, as tangents; replaces fovY
    Vec4 ToView(const Vec4& p) const { return Transpose(basis) * (p - pos); }
    Vec4 DirToView(const Vec4& d) const { return Transpose(basis) * d; }
};
