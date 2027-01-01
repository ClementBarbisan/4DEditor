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
    float worldRadius = 0;
    const ParticleSystem* particles = nullptr;     // drawn instead of `mesh`, which is then empty
    bool ghost = true;                             // false: too far away for an outline while off the slice
    bool outline = true; Vec4 tint{ 1, 1, 1, 1 }; float age = 0, random = 0;
    bool board = false; Vec4 right, up;            // a picture of the interface in the scene: one quad, from its middle to its edges. `particles` is then an empty system
};

enum class ViewMode { Slice, Projection, Both };   // cross-section, 4D wireframe, or the two combined

struct RenderOptions {
    ViewMode mode = ViewMode::Slice;
    bool grid = false, shadows = true, sky = true, lamp = false;      // lamp: some light where the scene has no directional one, to look at a prefab
    float ghostOpacity = 0, ghostRange = 4;        // outlines of off-slice objects
    float wireThickness = 1.6f;
    float time = 0;                                // seconds, for shaders
    bool applyEffects = true; std::vector<const FullscreenEffect*> effects;   // filled in from the scene
    std::vector<uint64_t> selected;
    Vec4 background{ 0.09f, 0.10f, 0.12f, 1 };     // used without sky
    const Camera4* shadowCamera = nullptr; bool keepShadows = false;   // VR: both eyes share the shadows, drawn around this camera with the first one
};
struct RenderStats { int drawn = 0, culled = 0; int tetrahedra = 0; };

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
struct Entry { const DrawItem* it; const Surface* s; int rank; float distance; };
void Order(std::vector<Entry>& list);
Entry MakeEntry(const DrawItem& it, const Surface& s, const Camera4& cam);
inline bool InSlice(const DrawItem& it, const Camera4& cam) { return std::fabs(cam.ToView(it.world.t).w) <= it.worldRadius; }
inline bool Clipped(const Surface& s) { return s.blend != Surface::Opaque || s.depth == Surface::OnlyBehind; }   // needs `discard`, which slows drawing down, so it has its own version of the shader
inline bool CastsShadow(const DrawItem& it, const Camera4& cam) { return it.mesh && it.castShadow && it.material && InSlice(it, cam) && !it.material->Look().SeeThrough() && it.material->Look().depth != Surface::HidesOnly && it.material->Look().stencil != Surface::StencilWriteInvisible; }
// The part of a mesh in the plane dot(normal, p) + offset = 0, as triangles.
void Slice(const Mesh4D& mesh, const Vec4& normal, float offset, std::vector<Vertex4>& out);
}
