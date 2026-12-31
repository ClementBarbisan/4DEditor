// Lines that show what a script does, such as where a ray went. Only the editor draws them, in the Scene view and in the Game view; finished games do not.
// With `seconds` they stay for that long, otherwise until the next frame: call it in every Update for a line that is always there.
#pragma once
#include "Physics4D.h"

namespace Gizmos {
inline const Vec4 kYellow{ 1, 0.85f, 0.2f, 1 };
void Line(Scene& scene, const Vec4& from, const Vec4& to, const Vec4& color = kYellow, float seconds = 0);
void Ray(Scene& scene, const Vec4& from, const Vec4& direction, const Vec4& color = kYellow, float seconds = 0);        // an arrow as long as the direction
void Point(Scene& scene, const Vec4& at, const Vec4& color = kYellow, float seconds = 0);                              // a small cross
void Sphere(Scene& scene, const Vec4& center, float radius, const Vec4& color = kYellow, float seconds = 0);
void Clear(Scene& scene);
// The same as ::Raycast, and shows it: green up to what was hit, with a cross and the direction of the surface there, or red all the way.
bool Raycast(Scene& scene, const Vec4& from, const Vec4& direction, float maxDistance, RayHit& hit, float radius = 0, const QueryFilter& filter = {}, float seconds = 0);
void ShowRay(Scene& scene, const Vec4& from, const Vec4& direction, float maxDistance, const RayHit* hit, float radius, float seconds);     // for a ray that was asked already; hit: null if there was none
}
