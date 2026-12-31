#include "Gizmos.h"
#include <algorithm>
#include <cmath>

static bool Fine(const Vec4& v) { for (int i = 0; i < 4; i++) if (!std::isfinite(v[i])) return false; return true; }
void Gizmos::Line(Scene& s, const Vec4& a, const Vec4& b, const Vec4& color, float seconds) {
    if (s.gizmos.size() >= 20000 || !Fine(a) || !Fine(b)) return;       // a script that never stops must not fill the memory
    s.gizmos.push_back({ a, b, color, std::max(seconds, 0.0f) });
}
void Gizmos::Ray(Scene& s, const Vec4& from, const Vec4& d, const Vec4& color, float seconds) {
    const Vec4 to = from + d; Line(s, from, to, color, seconds); const float l = Length(d); if (!(l > 1e-5f)) return;
    // The head: two strokes, away from the axis that the arrow follows most.
    const Vec4 n = d / l; int least = 0; for (int i = 1; i < 3; i++) if (std::fabs(n[i]) < std::fabs(n[least])) least = i; const Vec4 side = Normalize(Axis(least) - n * n[least]); const float h = std::min(l * 0.25f, 0.2f);
    for (float k : { -0.5f, 0.5f }) Line(s, to, to - n * h + side * (h * k), color, seconds);
}
void Gizmos::Point(Scene& s, const Vec4& at, const Vec4& color, float seconds) { for (int i = 0; i < 4; i++) Line(s, at - Axis(i) * 0.12f, at + Axis(i) * 0.12f, color, seconds); }
void Gizmos::Sphere(Scene& s, const Vec4& c, float radius, const Vec4& color, float seconds) {
    const int n = 32; for (int i = 0; i < 3; i++) for (int k = 0; k < n; k++) { auto at = [&](int q) { const float a = 2 * kPi * q / n; return c + Axis(i) * (std::cos(a) * radius) + Axis((i + 1) % 3) * (std::sin(a) * radius); }; Line(s, at(k), at(k + 1), color, seconds); }
}
void Gizmos::Clear(Scene& s) { s.gizmos.clear(); }
void Gizmos::ShowRay(Scene& s, const Vec4& from, const Vec4& direction, float maxDistance, const RayHit* hit, float radius, float seconds) {
    const float l = Length(direction); if (!(l > 0)) return; const Vec4 way = direction / l, green(0.3f, 1, 0.4f, 1), red(1, 0.3f, 0.25f, 1), blue(0.4f, 0.7f, 1, 1);
    const Vec4 end = from + way * (hit ? hit->distance : std::min(maxDistance, 1000.0f)); Line(s, from, end, hit ? green : red, seconds); if (radius > 0) Sphere(s, end, radius, hit ? green : red, seconds);
    if (hit) { Point(s, hit->point, green, seconds); Ray(s, hit->point, hit->normal * 0.5f, blue, seconds); }
}
bool Gizmos::Raycast(Scene& s, const Vec4& from, const Vec4& direction, float maxDistance, RayHit& hit, float radius, const QueryFilter& filter, float seconds) {
    const bool r = ::Raycast(s, from, direction, maxDistance, hit, radius, filter); ShowRay(s, from, direction, maxDistance, r ? &hit : nullptr, radius, seconds); return r;
}
