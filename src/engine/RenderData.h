// What the renderers for Direct3D and OpenGL ES have in common: what to draw, in which order, and the numbers shaders receive.
#pragma once
#include "Components.h"
#include "CustomShader.h"
#include "Mesh4D.h"
#include "Particles.h"
#include <string>
#include <vector>

struct DrawItem {
    uint64_t id = 0;
    const Mesh4D* mesh = nullptr;
    Affine4 world; Mat4 rotation; Vec4 scale;
    const Drawable* material = nullptr; bool castShadow = true;
    float worldRadius = 0; size_t cut = 0;         // items with the same number are cut alike: repetitions of an EndlessSpace
    const ParticleSystem* particles = nullptr;     // drawn instead of `mesh`, which is then empty
    bool ghost = true;                             // false: too far away for an outline while off the slice
    bool outline = true; Vec4 tint{ 1, 1, 1, 1 }; float age = 0, random = 0;
    bool board = false; Vec4 right, up;            // a picture of the interface in the scene: one quad, from its middle to its edges. `particles` is then an empty system
};

enum class ViewMode { Slice, Projection, Both };   // cross-section, 4D wireframe, or the two combined

struct RenderOptions {
    ViewMode mode = ViewMode::Slice;
    bool occlusion = true;            // leaves out what is behind other objects
    bool grid = false, shadows = true, sky = true, lamp = false;      // lamp: some light where the scene has no directional one, to look at a prefab
    float ghostOpacity = 0, ghostRange = 4;        // outlines of off-slice objects
    float wireThickness = 1.6f;
    float time = 0;                                // seconds, for shaders
    bool applyEffects = true; std::vector<const FullscreenEffect*> effects;   // filled in from the scene
    std::vector<uint64_t> selected;
    Vec4 background{ 0.09f, 0.10f, 0.12f, 1 };     // used without sky
    const Camera4* shadowCamera = nullptr; bool keepShadows = false;   // VR: both eyes share the shadows, drawn around this camera with the first one
};
struct RenderStats { int drawn = 0, culled = 0, hidden = 0, tetrahedra = 0; };

// The contents of the shaders' constant buffers, see Shaders.h.
struct FrameData {
    Mat4 proj, shadow, basis;
    Vec4 camPos, sunDir, sunColor, skyTop, skyHorizon, ground, up, lens, screen;
    Vec4 lightPos[8], lightColor[8]; Vec4 time;
};
struct ObjectData {
    Mat4 view, normal, rotation;
    Vec4 offset, scale, color, color2, emissive, material, wire, wireColor, texture, textureOffset, extra, particle;
};
struct PropertyData { Vec4 v[Shaders::kMaxProperties]; };
struct SpriteData { Vec4 center, x, y, tint, size; };

namespace RenderData {
constexpr int kShadowSize = 2048;
std::vector<DrawItem> Collect(const Scene& scene, const Camera4* viewer = nullptr);      // with a viewer, objects that are seen whole are moved to its W
std::vector<DrawItem> Seen(const Scene& scene, const Camera4& cam, const RenderOptions& opt = {}, float aspect = 2.5f);      // the same with the repetitions of an EndlessSpace
std::vector<const Light*> Lights(const Scene& scene);
std::vector<const FullscreenEffect*> Effects(const Scene& scene);
FrameData Frame(const Camera4& cam, int width, int height, const std::vector<const Light*>& lights, const Environment& env, const RenderOptions& opt, bool& useShadow);
ObjectData Object(const DrawItem& it, const Camera4& cam, const Surface* look, bool hasImage, bool hasBump, const float wire[4], const Vec4& wireColor);
void Sprites(const DrawItem& it, const Camera4& cam, const Surface& look, std::vector<SpriteData>& out);
// A project shader's values in the order of its declaration; textures get the names of its images.
void Properties(const ShaderInfo& info, const std::vector<ScriptProperty>& values, bool linear, PropertyData& data, std::vector<std::string>& textures);
// The box, along the axes of the view, around what the slice shows of an object. atEye: it reaches the eye, so that there is no box to look at.
struct SliceBox { Vec4 low, high; bool atEye = false; };
struct Entry { const DrawItem* it; const Surface* s; int rank; float distance; SliceBox box{}; };
void Order(std::vector<Entry>& list);
Entry MakeEntry(const DrawItem& it, const Surface& s, const Camera4& cam);
struct Plane { Vec4 n; float d; bool Is(const Plane& o, float radius) const { return Length(n - o.n) * radius + std::fabs(d - o.d) < 2e-5f; } };       // where the slice cuts a mesh, in its own axes
inline Plane PlaneOf(const DrawItem& it, const Camera4& cam) { const Vec4 ana = cam.basis.Col(3); Plane p; for (int c = 0; c < 4; c++) p.n[c] = Dot(it.world.m.Col(c), ana); p.d = Dot(ana, it.world.t - cam.pos); return p; }
struct Span { uint32_t first, count, vertex, vertices; }; Span SpanOf(const Mesh4D& mesh, const Plane& p);     // the indices, and the vertices they need, that a slice can meet: all, except for meshes in layers
size_t CountSlice(const Mesh4D& mesh, const Plane& p);     // how many corners the triangles of Slice have
// At most that many; quick when only the distance changes, as on the way along W.
struct CutSizes { uint64_t version = 0; Vec4 n; float low = 0, step = 0; std::vector<uint32_t> most; bool seen = false; size_t For(const Mesh4D& mesh, const Plane& p);
    bool Ready(const Mesh4D& mesh, const Plane& p) const { return mesh.layers || (!most.empty() && version == mesh.version && Length(n - p.n) * mesh.radius <= 1e-6f); } };     // For answers at once
inline bool InSlice(const DrawItem& it, const Camera4& cam) { return std::fabs(cam.ToView(it.world.t).w) <= it.worldRadius; }
// That box. False when nothing of the object can be in the picture.
bool InPicture(const DrawItem& it, const Camera4& cam, const Mat4& proj, SliceBox& box);
inline bool Clipped(const Surface& s) { return s.blend != Surface::Opaque || s.depth == Surface::OnlyBehind; }   // needs `discard`, which slows drawing down, so it has its own version of the shader
inline bool CastsShadow(const DrawItem& it, const Camera4& cam) { return it.mesh && it.castShadow && it.material && InSlice(it, cam) && !it.material->Look().SeeThrough() && it.material->Look().depth != Surface::HidesOnly && it.material->Look().stencil != Surface::StencilWriteInvisible; }
// The part of a mesh in the plane dot(normal, p) + offset = 0, as triangles.
void Slice(const Mesh4D& mesh, const Vec4& normal, float offset, std::vector<Vertex4>& out);
}
