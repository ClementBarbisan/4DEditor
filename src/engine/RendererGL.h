// The same renderer for OpenGL ES 3 and WebGL 2, used by games on the Quest and in browsers. There are no geometry shaders
// here, so objects are cut into triangles on the CPU, once for both eyes and only when their slice changes. Shaders come
// ready-made with the game, see Renderer::Portable. Images are kept top row first, as in Direct3D.
#pragma once
#include "RenderData.h"
#include <GLES3/gl3.h>
#include <map>
#include <string>
#include <vector>

struct RenderTarget {
    int width = 0, height = 0; GLuint srv = 0;     // the finished image
    GLuint fbo = 0, color = 0, depth = 0, resolvedFbo = 0, spare = 0, spareFbo = 0, depthTexture = 0, depthFbo = 0, stencil = 0, stencilFbo = 0; bool direct = false;
};
struct TextureView { GLuint color = 0, raw = 0; int width = 0, height = 0; };

class Renderer {
public:
    bool Init(const Json& shaders);
    void Resize(RenderTarget& t, int w, int h); static void Free(RenderTarget& t);
    void Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& opt);
    std::map<std::string, TextureView> pictures;     // of the interface in the scene, with names that start with @
    TextureView Texture(const std::string& name);
    static void Copy(GLuint from, GLuint to, int w, int h, bool flip);   // `to` is an sRGB texture, or 0 for the screen
    RenderStats stats;
private:
    struct Sampler { GLint t = 0, s = 0; };
    struct Program { GLuint id = 0; std::vector<Sampler> samplers; };
    struct Slot { GLuint vao = 0, vbo = 0; const Mesh4D* mesh = nullptr; uint64_t version = 0; Vec4 normal; float offset = 0; int count = 0; };
    struct Lines { GLuint vao = 0, vbo = 0; int count = 0, unused = 0; uint64_t version = 0; };
    Program* Use(const std::string& vs, const std::string& ps);
    GLuint Buffer(int binding, const void* data, size_t size);
    void BindTextures(const Program& p, bool pixelated); const Surface& Visible(const DrawItem& it);
    const Slot& Cut(size_t index, const DrawItem& it, const Camera4& cam); void SetObject(const DrawItem& it, const Camera4& cam, const Surface* look, const float wire[4], const Vec4& color);
    void BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear); bool Has(const std::string& ps) const { return sources.count("ps:" + ps) > 0; }
    void DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m); void ApplyEffects(RenderTarget& t, const RenderOptions& opt, const std::vector<int>& stencils);
    std::map<std::string, std::string> sources; std::map<std::string, Program> programs; std::map<std::string, TextureView> textures; std::vector<Slot> slots; std::map<const Mesh4D*, Lines> lines;
    std::vector<GLuint> buffers; size_t nextBuffer = 0; GLuint bound[10] = {}, samplers[5] = {}, shadowMap = 0, shadowFbo = 0, empty = 0, white = 0, spriteVao = 0, spriteVbo = 0; std::vector<Vertex4> scratch; bool effectsUsed = false;
};
