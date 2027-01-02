#include "RendererGL.h"
#include "Assets.h"
#include "Image.h"
#include "Log.h"
#include "Material.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef __ANDROID__
#include <EGL/egl.h>
#include <GLES2/gl2ext.h>
#endif
using namespace RenderData;

namespace {
constexpr int kSamples = 4;
enum { Compare, Smooth, Clamp, Pixelated, Nearest };
GLuint CompileOne(GLenum type, const std::string& code, const std::string& name) {
    GLuint s = glCreateShader(type); const char* c = code.c_str(); glShaderSource(s, 1, &c, nullptr); glCompileShader(s); GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1500] = ""; glGetShaderInfoLog(s, sizeof log, nullptr, log); LOG_ERROR("Shader %s: %s", name.c_str(), log); } return s;
}
GLuint LinkTwo(const std::string& vs, const std::string& ps, const std::string& name) {
    GLuint v = CompileOne(GL_VERTEX_SHADER, vs, name), f = CompileOne(GL_FRAGMENT_SHADER, ps, name), p = glCreateProgram(); glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p); glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok); if (!ok) { char log[1500] = ""; glGetProgramInfoLog(p, sizeof log, nullptr, log); LOG_ERROR("Shader %s: %s", name.c_str(), log); glDeleteProgram(p); return 0; } return p;
}
GLuint NewTexture(GLenum format, int w, int h) { GLuint t; glGenTextures(1, &t); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t); glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST); return t; }
GLuint NewFbo(GLuint color, GLenum depthPoint = 0, GLuint depth = 0) {
    GLuint f; glGenFramebuffers(1, &f); glBindFramebuffer(GL_FRAMEBUFFER, f); if (color) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0); if (depth) glFramebufferTexture2D(GL_FRAMEBUFFER, depthPoint, GL_TEXTURE_2D, depth, 0);
    if (!color) { GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE); } return f;
}
const char* const kFull = "#version 300 es\nout vec2 uv; void main() { vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0); uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }";
}

void Renderer::Copy(GLuint from, GLuint to, int w, int h, bool flip) {
    static GLuint program = 0, vao = 0; static GLint uFlip, uLinear; static std::map<GLuint, GLuint> fbos;
    if (!program) {
        program = LinkTwo(kFull, "#version 300 es\nprecision highp float; in vec2 uv; out vec4 c; uniform sampler2D image; uniform float flip, linear; void main() { c = texture(image, vec2(uv.x, flip > 0.5 ? 1.0 - uv.y : uv.y)); if (linear > 0.5) c.rgb = mix(c.rgb / 12.92, pow((c.rgb + 0.055) / 1.055, vec3(2.4)), step(0.04045, c.rgb)); }", "copy");
        uFlip = glGetUniformLocation(program, "flip"); uLinear = glGetUniformLocation(program, "linear"); glGenVertexArrays(1, &vao);
    }
    GLuint fbo = 0; if (to) { auto& f = fbos[to]; if (!f) f = NewFbo(to); fbo = f; }
    // Writing to an sRGB image encodes; the picture is encoded already, so it is decoded first.
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, w, h); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_SCISSOR_TEST); glUseProgram(program); glUniform1f(uFlip, flip); glUniform1f(uLinear, to != 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, from); glBindSampler(0, 0); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, 3); glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

bool Renderer::Init(const Json& shaders) {
    for (const char* k : { "vs", "ps" }) if (auto* o = shaders.Find(k)) for (auto& m : o->obj) sources[std::string(k) + ":" + m.first] = m.second.str;
    if (sources.size() < 10) { LOG_ERROR("The game's shaders are missing"); return false; }
    glGenVertexArrays(1, &empty); glGenSamplers(5, samplers); float most = 1;
    glGetFloatv(0x84FF, &most); while (glGetError()) {}                            // anisotropic filtering, where available
    for (int i = 0; i < 5; i++) {
        GLuint s = samplers[i]; bool wrap = i == Smooth || i == Pixelated; for (GLenum e : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T }) glSamplerParameteri(s, e, wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, i == Nearest ? GL_NEAREST : wrap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, i == Nearest || i == Pixelated ? GL_NEAREST : GL_LINEAR);
        if (i == Compare) { glSamplerParameteri(s, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glSamplerParameteri(s, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL); }
        if (i == Smooth && most > 1) glSamplerParameterf(s, 0x84FE, std::min(most, 8.0f));
    }
    shadowMap = NewTexture(GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize); shadowFbo = NewFbo(0, GL_DEPTH_ATTACHMENT, shadowMap);
    white = NewTexture(GL_RGBA8, 1, 1); const uint32_t one = 0xFFFFFFFF; glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &one);
    glGenVertexArrays(1, &spriteVao); glGenBuffers(1, &spriteVbo); glBindVertexArray(spriteVao); glBindBuffer(GL_ARRAY_BUFFER, spriteVbo);
    for (int i = 0; i < 5; i++) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(SpriteData), (void*)(size_t)(i * 16)); glVertexAttribDivisor(i, 1); }
    glBindVertexArray(0); glBindFramebuffer(GL_FRAMEBUFFER, 0); return glGetError() == 0 && Use("mesh", "solid") && Use("full", "sky");
}
Renderer::Program* Renderer::Use(const std::string& vs, const std::string& ps) {
    auto& p = programs[vs + "+" + ps];
    if (!p.id) {
        if (!sources.count("vs:" + vs) || !Has(ps) || !(p.id = LinkTwo(sources["vs:" + vs], sources["ps:" + ps], vs + "+" + ps))) { p.id = ~0u; return nullptr; }
        for (int b = 0; b < 3; b++) { GLuint i = glGetUniformBlockIndex(p.id, ("B" + std::to_string(b)).c_str()); if (i != GL_INVALID_INDEX) glUniformBlockBinding(p.id, i, b); }
        glUseProgram(p.id); GLint n = 0; glGetProgramiv(p.id, GL_ACTIVE_UNIFORMS, &n);
        for (GLint i = 0; i < n; i++) { char name[64]; GLint size; GLenum type; glGetActiveUniform(p.id, i, sizeof name, nullptr, &size, &type, name); Sampler s; if (sscanf(name, "t%d_s%d", &s.t, &s.s) == 2 && s.t < 10) { glUniform1i(glGetUniformLocation(p.id, name), (GLint)p.samplers.size()); p.samplers.push_back(s); } }
    }
    if (p.id == ~0u) return nullptr; glUseProgram(p.id); return &p;
}
GLuint Renderer::Buffer(int binding, const void* data, size_t size) {          // a fresh one for every use, so that nothing waits for the GPU
    if (nextBuffer == buffers.size()) { buffers.push_back(0); glGenBuffers(1, &buffers.back()); } GLuint b = buffers[nextBuffer++];
    glBindBuffer(GL_UNIFORM_BUFFER, b); glBufferData(GL_UNIFORM_BUFFER, size, data, GL_STREAM_DRAW); glBindBufferBase(GL_UNIFORM_BUFFER, binding, b); return b;
}
void Renderer::BindTextures(const Program& p, bool pixelated) {
    for (size_t i = 0; i < p.samplers.size(); i++) { auto& s = p.samplers[i]; glActiveTexture(GL_TEXTURE0 + (GLenum)i); glBindTexture(GL_TEXTURE_2D, bound[s.t] ? bound[s.t] : white); glBindSampler((GLuint)i, samplers[s.t == 4 || s.t == 5 ? Nearest : s.s == 0 ? Compare : s.s == 2 ? Clamp : pixelated ? Pixelated : Smooth]); }
}
TextureView Renderer::Texture(const std::string& name) {
    if (name.empty()) return {}; if (name[0] == '@') { auto p = pictures.find(name); return p == pictures.end() ? TextureView() : p->second; } auto f = textures.find(name); if (f != textures.end()) return f->second;
    TextureView v; Image im; if (Assets::SafeName(name) && LoadImageFile(Assets::Root() + "/textures/" + name, im)) {
        int levels = 1; while (std::max(im.width, im.height) >> levels) levels++; v.width = im.width; v.height = im.height;
        for (GLuint* t : { &v.color, &v.raw }) { glGenTextures(1, t); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, *t); glTexStorage2D(GL_TEXTURE_2D, levels, t == &v.color ? GL_SRGB8_ALPHA8 : GL_RGBA8, im.width, im.height); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, im.width, im.height, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data()); glGenerateMipmap(GL_TEXTURE_2D); }
    } else LOG_ERROR("Texture '%s' could not be read", name.c_str());
    return textures[name] = v;
}

void Renderer::Free(RenderTarget& t) {
    for (GLuint* x : { &t.srv, &t.spare, &t.depthTexture, &t.stencil }) if (*x) glDeleteTextures(1, x); for (GLuint* x : { &t.fbo, &t.resolvedFbo, &t.spareFbo, &t.depthFbo, &t.stencilFbo }) if (*x) glDeleteFramebuffers(1, x); for (GLuint* x : { &t.color, &t.depth }) if (*x) glDeleteRenderbuffers(1, x); t = {};
}
void Renderer::Resize(RenderTarget& t, int w, int h) {
    w = std::clamp(w, 8, 8192); h = std::clamp(h, 8, 8192); if (t.width == w && t.height == h && !(t.direct && effectsUsed)) return;
    Free(t); t.width = w; t.height = h; t.srv = NewTexture(GL_RGBA8, w, h); t.resolvedFbo = NewFbo(t.srv);
#ifdef __ANDROID__
    // The Quest's GPU draws in tiles and can smooth edges inside them, without ever storing the larger image.
    static auto texture = (PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC)eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"); static auto storage = (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC)eglGetProcAddress("glRenderbufferStorageMultisampleEXT");
    if (texture && storage && !effectsUsed) {
        glGenRenderbuffers(1, &t.depth); glBindRenderbuffer(GL_RENDERBUFFER, t.depth); storage(GL_RENDERBUFFER, kSamples, GL_DEPTH24_STENCIL8, w, h); glGenFramebuffers(1, &t.fbo); glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
        texture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.srv, 0, kSamples); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t.depth); t.direct = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE; if (t.direct) return; glDeleteFramebuffers(1, &t.fbo); glDeleteRenderbuffers(1, &t.depth);
    }
#endif
    glGenRenderbuffers(1, &t.color); glBindRenderbuffer(GL_RENDERBUFFER, t.color); glRenderbufferStorageMultisample(GL_RENDERBUFFER, kSamples, GL_RGBA8, w, h);
    glGenRenderbuffers(1, &t.depth); glBindRenderbuffer(GL_RENDERBUFFER, t.depth); glRenderbufferStorageMultisample(GL_RENDERBUFFER, kSamples, GL_DEPTH24_STENCIL8, w, h);
    glGenFramebuffers(1, &t.fbo); glBindFramebuffer(GL_FRAMEBUFFER, t.fbo); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t.color); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t.depth);
}

const Surface& Renderer::Visible(const DrawItem& it) {
    const Surface& s = it.material->Look(); bool lost = !s.texture.empty() && s.texture[0] != '@' && !Texture(s.texture).color;
    if (!lost && !s.shader.empty()) lost = !Shaders::Find(s.shader) || !Has(s.shader + (Clipped(s) ? "|clipped" : "") + (it.particles ? "|sprite" : "")); return lost ? Materials::Missing() : s;
}
const Renderer::Slot& Renderer::Cut(size_t index, const DrawItem& it, const Camera4& cam) {
    if (index >= slots.size()) slots.resize(index + 1); auto& s = slots[index]; Vec4 ana = cam.basis.Col(3), n; for (int c = 0; c < 4; c++) n[c] = Dot(it.world.m.Col(c), ana); float d = Dot(ana, it.world.t - cam.pos);
    if (s.mesh == it.mesh && s.version == it.mesh->version && Length(n - s.normal) * it.mesh->radius + std::fabs(d - s.offset) < 2e-5f) return s;
    if (!s.vao) { glGenVertexArrays(1, &s.vao); glGenBuffers(1, &s.vbo); glBindVertexArray(s.vao); glBindBuffer(GL_ARRAY_BUFFER, s.vbo); for (int i = 0; i < 3; i++) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex4), (void*)(size_t)(i * 16)); } }
    Slice(*it.mesh, n, d, scratch); s.mesh = it.mesh; s.version = it.mesh->version; s.normal = n; s.offset = d; s.count = (int)scratch.size(); glBindBuffer(GL_ARRAY_BUFFER, s.vbo); glBufferData(GL_ARRAY_BUFFER, scratch.size() * sizeof(Vertex4), scratch.data(), GL_DYNAMIC_DRAW); return s;
}
void Renderer::SetObject(const DrawItem& it, const Camera4& cam, const Surface* m, const float wire[4], const Vec4& color) {
    TextureView image, bump; if (m) { image = Texture(m->texture); bump = Texture(m->normalMap); bound[1] = image.color; bound[2] = bump.raw; }
    ObjectData o = Object(it, cam, m, image.color, bump.raw, wire, color); Buffer(1, &o, sizeof o);
}
void Renderer::BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear) {
    auto* info = Shaders::Find(shader); if (!info) return; PropertyData data; std::vector<std::string> names; Properties(*info, values, linear, data, names); Buffer(2, &data, sizeof data);
    for (size_t i = 0; i < names.size() && i < Shaders::kMaxTextures; i++) { auto v = Texture(names[i]); bound[6 + i] = linear ? v.color : v.raw; }
}
void Renderer::DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m) {
    static std::vector<SpriteData> list; Sprites(it, cam, m, list); if (list.empty()) return;
    auto* p = Use("sprite", m.shader.empty() ? Clipped(m) ? "spriteClipped" : "sprite" : m.shader + (Clipped(m) ? "|clipped" : "") + "|sprite"); if (!p) return; BindTextures(*p, m.pixelated);
    glBindBuffer(GL_ARRAY_BUFFER, spriteVbo); glBufferData(GL_ARRAY_BUFFER, list.size() * sizeof(SpriteData), list.data(), GL_STREAM_DRAW); glBindVertexArray(spriteVao); glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)list.size());
}
void Renderer::ApplyEffects(RenderTarget& t, const RenderOptions& opt, const std::vector<int>& stencils) {
    if (!t.depthTexture) {
        t.depthTexture = NewTexture(GL_DEPTH24_STENCIL8, t.width, t.height); t.depthFbo = NewFbo(0, GL_DEPTH_STENCIL_ATTACHMENT, t.depthTexture); t.spare = NewTexture(GL_RGBA8, t.width, t.height); t.spareFbo = NewFbo(t.spare);
        t.stencil = NewTexture(GL_R8, t.width, t.height); t.stencilFbo = NewFbo(t.stencil, GL_DEPTH_STENCIL_ATTACHMENT, t.depthTexture);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, t.fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t.depthFbo); glBlitFramebuffer(0, 0, t.width, t.height, 0, 0, t.width, t.height, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    // Stencil values cannot be read by shaders in WebGL, so they are turned into an image, one value at a time.
    static GLuint value = 0; static GLint uValue = 0; if (!value) { value = LinkTwo(kFull, "#version 300 es\nprecision highp float; in vec2 uv; out vec4 c; uniform float value; void main() { c = vec4(value); }", "stencil"); uValue = glGetUniformLocation(value, "value"); }
    const float zero[4] = {}; glBindFramebuffer(GL_FRAMEBUFFER, t.stencilFbo); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glClearBufferfv(GL_COLOR, 0, zero); glUseProgram(value); glBindVertexArray(empty); glEnable(GL_STENCIL_TEST); glStencilMask(0); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    for (int s : stencils) { glStencilFunc(GL_EQUAL, s, 0xFF); glUniform1f(uValue, s / 255.0f); glDrawArrays(GL_TRIANGLES, 0, 3); } glDisable(GL_STENCIL_TEST);
    for (auto* e : opt.effects) {
        if (e->shader.empty() || !Shaders::Find(e->shader)) continue; auto* p = Use("full", e->shader); if (!p) continue;
        BindProperties(e->shader, e->properties, false); bound[3] = t.srv; bound[4] = t.depthTexture; bound[5] = t.stencil; BindTextures(*p, false); glBindFramebuffer(GL_FRAMEBUFFER, t.spareFbo); glDrawArrays(GL_TRIANGLES, 0, 3);
        std::swap(t.srv, t.spare); std::swap(t.resolvedFbo, t.spareFbo);
    }
}

void Renderer::Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& given) {
    RenderOptions opt = given; opt.effects = Effects(scene); if (!opt.effects.empty() && !effectsUsed) { effectsUsed = true; Resize(t, t.width, t.height); }
    auto items = Seen(scene, cam, opt, (float)t.width / std::max(t.height, 1)); auto lights = Lights(scene); stats = {}; nextBuffer = opt.keepShadows ? nextBuffer : 0;
    bool useShadow; FrameData f = Frame(cam, t.width, t.height, lights, scene.env, opt, useShadow); Buffer(0, &f, sizeof f); const float noWire[4] = { 0, 1, 1, 1 };
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glColorMask(1, 1, 1, 1); glDepthMask(GL_TRUE); glStencilMask(0xFF); glDepthRangef(0, 1); glBlendEquation(GL_FUNC_ADD); bound[0] = shadowMap;
    if (useShadow && !opt.keepShadows) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo); glViewport(0, 0, kShadowSize, kShadowSize); glClearDepthf(1); glClear(GL_DEPTH_BUFFER_BIT); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 0);
        if (Use("shadow", "nothing")) for (size_t i = 0; i < items.size(); i++) if (CastsShadow(items[i], cam)) { auto& s = Cut(items[i].cut, items[i], cam); if (!s.count) continue; SetObject(items[i], cam, nullptr, noWire, {}); glBindVertexArray(s.vao); glDrawArrays(GL_TRIANGLES, 0, s.count); }
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo); glViewport(0, 0, t.width, t.height); glClearColor(opt.background.x, opt.background.y, opt.background.z, opt.background.w); glClearDepthf(1); glClearStencil(0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    if (opt.sky && Use("full", "sky")) { glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glBindVertexArray(empty); glDrawArrays(GL_TRIANGLES, 0, 3); }
    std::vector<Entry> list; std::vector<int> stencils;
    for (auto& it : items) { if (!it.material || (!it.particles && !InSlice(it, cam)) || cam.ToView(it.world.t).z < -it.worldRadius) { stats.culled++; continue; } if (SliceBox b; it.mesh && !it.particles && !InPicture(it, cam, f.proj, b)) { stats.culled++; continue; } list.push_back(MakeEntry(it, Visible(it), cam)); }
    Order(list); glEnable(GL_DEPTH_TEST);
    for (auto& e : list) {
        const Surface& m = *e.s; const bool hidden = m.stencil == Surface::StencilWriteInvisible, writes = hidden || m.stencil == Surface::StencilWrite, behind = m.depth == Surface::OnlyBehind;
        if (writes && std::find(stencils.begin(), stencils.end(), m.stencilValue) == stencils.end()) stencils.push_back(m.stencilValue);
        if (m.SeeThrough()) { glEnable(GL_BLEND); if (m.blend == Surface::Additive) glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE); else glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); } else glDisable(GL_BLEND);
        const bool shown = !hidden && m.depth != Surface::HidesOnly; glColorMask(shown, shown, shown, shown); glDepthMask(!m.SeeThrough() && !behind && !hidden); glDepthFunc(behind ? GL_GREATER : GL_LEQUAL); glDepthRangef(0, m.depth == Surface::AlwaysOnTop ? 0.05f : 1);
        if (m.stencil == Surface::NoStencil) glDisable(GL_STENCIL_TEST); else { glEnable(GL_STENCIL_TEST); glStencilMask(writes ? 0xFF : 0); glStencilOp(GL_KEEP, GL_KEEP, writes ? GL_REPLACE : GL_KEEP); glStencilFunc(m.stencil == Surface::StencilInside ? GL_EQUAL : m.stencil == Surface::StencilOutside ? GL_NOTEQUAL : GL_ALWAYS, m.stencilValue, 0xFF); }
        SetObject(*e.it, cam, &m, noWire, {}); if (!m.shader.empty()) BindProperties(m.shader, m.shaderProperties, true); stats.drawn++;
        if (e.it->particles) { DrawParticles(*e.it, cam, m); continue; }
        auto* p = Use("mesh", m.shader.empty() ? Clipped(m) ? "clipped" : "solid" : m.shader + (Clipped(m) ? "|clipped" : "")); if (!p) continue;
        auto& s = Cut(e.it->cut, *e.it, cam); if (!s.count) continue; BindTextures(*p, m.pixelated); glBindVertexArray(s.vao); glDrawArrays(GL_TRIANGLES, 0, s.count); stats.tetrahedra += s.count / 3;
    }
    for (auto i = lines.begin(); i != lines.end();) if (i->second.version && ++i->second.unused > 600) { glDeleteVertexArrays(1, &i->second.vao); glDeleteBuffers(1, &i->second.vbo); i = lines.erase(i); } else ++i;     // of models that moved and are gone
    glColorMask(1, 1, 1, 1); glDisable(GL_STENCIL_TEST); glDepthRangef(0, 1); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE); glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    if (opt.ghostOpacity > 0.001f && Use("line", "line")) for (auto& it : items) {
        if (!it.mesh || !it.outline || !it.ghost || it.mesh->edges.empty() || it.mesh->name == "Terrain" || std::fabs(cam.ToView(it.world.t).w) - it.worldRadius > opt.ghostRange) continue;
        Settle(*it.mesh); auto& l = lines[it.mesh]; if (!l.vao) { glGenVertexArrays(1, &l.vao); glGenBuffers(1, &l.vbo); glBindVertexArray(l.vao); glBindBuffer(GL_ARRAY_BUFFER, l.vbo); glBufferData(GL_ARRAY_BUFFER, it.mesh->edges.size() * 16, it.mesh->edges.data(), GL_STATIC_DRAW); for (int i = 0; i < 2; i++) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, 32, (void*)(size_t)(i * 16)); glVertexAttribDivisor(i, 1); } l.count = (int)it.mesh->edges.size() / 2; l.version = it.mesh->version; }
        else if (l.version != it.mesh->version) { glBindBuffer(GL_ARRAY_BUFFER, l.vbo); glBufferData(GL_ARRAY_BUFFER, it.mesh->edges.size() * 16, it.mesh->edges.data(), GL_DYNAMIC_DRAW); l.count = (int)it.mesh->edges.size() / 2; l.version = it.mesh->version; } l.unused = 0;
        const float p[4] = { 0, std::max(it.worldRadius * 2, 0.01f), opt.ghostRange, 1 }; SetObject(it, cam, nullptr, p, { -1, 0, 0, opt.ghostOpacity }); glBindVertexArray(l.vao); glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, l.count);
    }
    glDisable(GL_BLEND);
    if (!t.direct) { glBindFramebuffer(GL_READ_FRAMEBUFFER, t.fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t.resolvedFbo); glBlitFramebuffer(0, 0, t.width, t.height, 0, 0, t.width, t.height, GL_COLOR_BUFFER_BIT, GL_NEAREST); }
    else { glBindFramebuffer(GL_FRAMEBUFFER, t.fbo); const GLenum drop[] = { GL_DEPTH_STENCIL_ATTACHMENT }; glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, drop); }
    if (!opt.effects.empty() && !t.direct) ApplyEffects(t, opt, stencils);
    glBindVertexArray(0); glDepthMask(GL_TRUE); for (GLuint i = 0; i < 10; i++) glBindSampler(i, 0); glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
