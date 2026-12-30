// The renderer for Vulkan, used by games on Windows and on the Quest that were built for it. Like the one for OpenGL ES it
// receives objects cut into triangles on the CPU, and ready-made shaders that come with the game, see ToSpirv in Export.cpp.
#pragma once
#include "RenderData.h"
#include "Vulkan.h"
#include <map>
#include <string>
#include <vector>

struct RenderTarget {
    int width = 0, height = 0; VkImageView srv = VK_NULL_HANDLE;        // the finished image
    Vk::Image resolved, color, depth, spare, flatDepth, stencil; VkFramebuffer main = VK_NULL_HANDLE, mainKeep = VK_NULL_HANDLE, mainSpare = VK_NULL_HANDLE, keepSpare = VK_NULL_HANDLE, flat = VK_NULL_HANDLE, spareFlat = VK_NULL_HANDLE, stencilOnly = VK_NULL_HANDLE;
};
struct TextureView { VkImageView color = VK_NULL_HANDLE, raw = VK_NULL_HANDLE; int width = 0, height = 0; };

class Renderer {
public:
    bool Init(const Json& shaders);
    void Resize(RenderTarget& t, int w, int h); static void Free(RenderTarget& t);
    static void MakeFlat(RenderTarget& t, int w, int h);                            // only a picture, for text
    void Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& opt);
    std::map<std::string, TextureView> pictures;     // of the interface in the scene, with names that start with @
    TextureView Texture(const std::string& name);
    static VkRenderPass FlatPass(); static void BeginFlat(RenderTarget& t, const float* clear); static void EndFlat();     // draws over the finished image, for ImGui; clear may be null
    static void CopyBits(RenderTarget& t, VkImage to, int w, int h);                // to a headset's image
    RenderStats stats;
private:
    enum Pass { ShadowPass, MainPass, KeepPass, StencilPass, FlatPassId };
    struct State { Pass pass = MainPass; int blend = 0, stencil = 0; bool colors = true, test = true, write = true, behind = false; };
    struct Module { VkShaderModule module = VK_NULL_HANDLE; std::vector<uint32_t> textures; };
    struct Program { bool ok = false; Module *vs = nullptr, *ps = nullptr; VkDescriptorSetLayout set = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; std::map<uint32_t, VkPipeline> pipelines; int kind = 0; };
    struct Slot { const Mesh4D* mesh = nullptr; uint64_t version = 0; Vec4 normal; float offset = 0; std::vector<Vertex4> vertices; uint64_t batch = 0; Vk::Place place; };
    struct Bound { VkImageView view = VK_NULL_HANDLE; bool depth = false; };
    bool Use(const std::string& vs, const std::string& ps, const State& s); void Flush(bool pixelated); VkPipeline Make(Program& p, const State& s); bool Has(const std::string& ps) const { return modules.count("ps:" + ps) > 0; }
    void Constants(int binding, const void* data, size_t size); const Surface& Visible(const DrawItem& it); const Slot& Cut(size_t index, const DrawItem& it, const Camera4& cam);
    void SetObject(const DrawItem& it, const Camera4& cam, const Surface* look, const float wire[4], const Vec4& color); void BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear);
    void DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m, State s); void ApplyEffects(RenderTarget& t, const RenderOptions& opt, const std::vector<int>& stencils);
    std::map<std::string, Module> modules; std::map<std::string, Program> programs; Program* program = nullptr; std::map<std::string, TextureView> textures; std::vector<Slot> slots; std::map<const Mesh4D*, std::pair<uint64_t, Vk::Place>> lines;
    Vk::Place constants[3]; VkDeviceSize constantSize[3] = {}; Bound bound[10]; VkSampler samplers[5] = {}; Vk::Image shadowMap, white; VkFramebuffer shadowFrame = VK_NULL_HANDLE;
};
