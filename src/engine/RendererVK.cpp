#include "RendererVK.h"
#include "Assets.h"
#include "Image.h"
#include "Log.h"
#include "Material.h"
#include <algorithm>
#include <cmath>
#include <cstring>
using namespace RenderData;

namespace {
constexpr VkSampleCountFlagBits kSamples = VK_SAMPLE_COUNT_4_BIT; constexpr VkFormat kColor = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkImageAspectFlags kBoth = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, kColorAspect = VK_IMAGE_ASPECT_COLOR_BIT; constexpr VkImageUsageFlags kPicture = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
enum { Compare, Smooth, Clamp, Pixelated, Nearest }; enum { MeshKind, SpriteKind, LineKind, FullKind };
VkRenderPass passes[5] = {}, clearFlat = VK_NULL_HANDLE; VkDevice Dev() { return Vk::Get().device; }

VkAttachmentDescription2 Attachment(VkFormat f, VkSampleCountFlagBits samples, VkAttachmentLoadOp load, bool store, VkImageLayout from, VkImageLayout to) {
    VkAttachmentDescription2 a{ VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2 }; a.format = f; a.samples = samples; a.loadOp = a.stencilLoadOp = load; a.storeOp = a.stencilStoreOp = store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE; a.initialLayout = from; a.finalLayout = to; return a;
}
// color, depth, resolve, depthResolve: places in the list of attachments, or -1.
VkRenderPass MakePass(const std::vector<VkAttachmentDescription2>& list, int color, int depth, int resolve, int depthResolve, VkImageLayout depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
    auto ref = [](int i, VkImageLayout l, VkImageAspectFlags a) { VkAttachmentReference2 r{ VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2 }; r.attachment = i < 0 ? VK_ATTACHMENT_UNUSED : (uint32_t)i; r.layout = l; r.aspectMask = a; return r; };
    VkAttachmentReference2 c = ref(color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColorAspect), d = ref(depth, depthLayout, kBoth), r = ref(resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColorAspect), z = ref(depthResolve, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, kBoth);
    VkSubpassDescription2 s{ VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2 }; s.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; if (color >= 0) { s.colorAttachmentCount = 1; s.pColorAttachments = &c; } if (depth >= 0) s.pDepthStencilAttachment = &d; if (resolve >= 0) s.pResolveAttachments = &r;
    VkSubpassDescriptionDepthStencilResolve dr{ VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE }; dr.depthResolveMode = dr.stencilResolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT; dr.pDepthStencilResolveAttachment = &z; if (depthResolve >= 0) s.pNext = &dr;
    const VkPipelineStageFlags draw = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, others = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT; const VkAccessFlags writes = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, reads = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    VkSubpassDependency2 dep[2] = { { VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2 }, { VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2 } }; dep[0].srcSubpass = VK_SUBPASS_EXTERNAL; dep[0].srcStageMask = draw | others; dep[0].srcAccessMask = writes | VK_ACCESS_TRANSFER_WRITE_BIT; dep[0].dstStageMask = draw | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; dep[0].dstAccessMask = writes | reads | VK_ACCESS_SHADER_READ_BIT;
    dep[1].dstSubpass = VK_SUBPASS_EXTERNAL; dep[1].srcStageMask = draw; dep[1].srcAccessMask = writes; dep[1].dstStageMask = draw | others; dep[1].dstAccessMask = writes | reads | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    VkRenderPassCreateInfo2 i{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2 }; i.attachmentCount = (uint32_t)list.size(); i.pAttachments = list.data(); i.subpassCount = 1; i.pSubpasses = &s; i.dependencyCount = 2; i.pDependencies = dep; VkRenderPass p = VK_NULL_HANDLE; Vk::Ok(vkCreateRenderPass2KHR(Dev(), &i, nullptr, &p), "making a render pass"); return p;
}
void MakePasses() {
    if (clearFlat) return; const auto none = VK_ATTACHMENT_LOAD_OP_DONT_CARE, clear = VK_ATTACHMENT_LOAD_OP_CLEAR, load = VK_ATTACHMENT_LOAD_OP_LOAD; const auto one = VK_SAMPLE_COUNT_1_BIT; const auto fresh = VK_IMAGE_LAYOUT_UNDEFINED, read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, readDepth = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, target = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, depth = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL; const VkFormat ds = Vk::Get().depthStencil;
    passes[0] = MakePass({ Attachment(Vk::Get().shadow, one, clear, true, fresh, readDepth) }, -1, 0, -1, -1);
    std::vector<VkAttachmentDescription2> a{ Attachment(kColor, kSamples, clear, false, fresh, target), Attachment(ds, kSamples, clear, false, fresh, depth), Attachment(kColor, one, none, true, fresh, read) }; passes[1] = MakePass(a, 0, 1, 2, -1);
    // Stored although only the resolved copy is needed: some drivers otherwise drop parts of the stencil before resolving it.
    a[1].storeOp = a[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE; a.push_back(Attachment(ds, one, none, true, fresh, readDepth)); passes[2] = MakePass(a, 0, 1, 2, 3);
    passes[3] = MakePass({ Attachment(VK_FORMAT_R8_UNORM, one, clear, true, fresh, read), Attachment(ds, one, load, true, readDepth, readDepth) }, 0, 1, -1, -1, readDepth);
    passes[4] = MakePass({ Attachment(kColor, one, load, true, read, read) }, 0, -1, -1, -1); clearFlat = MakePass({ Attachment(kColor, one, clear, true, fresh, read) }, 0, -1, -1, -1);
}
VkFramebuffer Frame(VkRenderPass p, std::vector<VkImageView> views, int w, int h) { VkFramebufferCreateInfo i{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO }; i.renderPass = p; i.attachmentCount = (uint32_t)views.size(); i.pAttachments = views.data(); i.width = w; i.height = h; i.layers = 1; VkFramebuffer f = VK_NULL_HANDLE; Vk::Ok(vkCreateFramebuffer(Dev(), &i, nullptr, &f), "making a render target"); return f; }
void Begin(VkRenderPass p, VkFramebuffer f, int w, int h, std::vector<VkClearValue> clear) {
    VkRenderPassBeginInfo i{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO }; i.renderPass = p; i.framebuffer = f; i.renderArea.extent = { (uint32_t)w, (uint32_t)h }; i.clearValueCount = (uint32_t)clear.size(); i.pClearValues = clear.data(); VkCommandBuffer c = Vk::Commands(); vkCmdBeginRenderPass(c, &i, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport v{ 0, 0, (float)w, (float)h, 0, 1 }; vkCmdSetViewport(c, 0, 1, &v); vkCmdSetScissor(c, 0, 1, &i.renderArea);
}
VkClearValue Color(float r, float g, float b, float a) { VkClearValue v; v.color = { { r, g, b, a } }; return v; }
VkClearValue Depth() { VkClearValue v; v.depthStencil = { 1, 0 }; return v; }
std::vector<uint32_t> FromBase64(const char* s) {
    std::string out; uint32_t v = 0; int bits = 0; for (; *s; s++) { int c = *s >= 'A' && *s <= 'Z' ? *s - 'A' : *s >= 'a' && *s <= 'z' ? *s - 'a' + 26 : *s >= '0' && *s <= '9' ? *s - '0' + 52 : *s == '+' ? 62 : *s == '/' ? 63 : -1; if (c < 0) break; v = v << 6 | (uint32_t)c; bits += 6; if (bits >= 8) { bits -= 8; out += (char)(v >> bits & 255); } }
    std::vector<uint32_t> r(out.size() / 4); memcpy(r.data(), out.data(), r.size() * 4); return r;
}
Vk::Image LoadTexture(const Image& im, VkFormat format) {
    int levels = 1; while (std::max(im.width, im.height) >> levels) levels++; VkFormatProperties p; vkGetPhysicalDeviceFormatProperties(Vk::Get().gpu, format, &p); const auto need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT; if ((p.optimalTilingFeatures & need) != need) levels = 1;
    Vk::Image r = Vk::MakeImage(im.width, im.height, format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, kColorAspect, VK_SAMPLE_COUNT_1_BIT, levels); auto place = Vk::Upload(im.rgba.data(), im.rgba.size()); if (!r.view || !place.buffer) return {};
    VkCommandBuffer c = Vk::Setup(); Vk::Change(c, r.image, Vk::kNew, Vk::kTo, kColorAspect, 0, levels); VkBufferImageCopy b{}; b.bufferOffset = place.offset; b.imageSubresource = { kColorAspect, 0, 0, 1 }; b.imageExtent = { (uint32_t)im.width, (uint32_t)im.height, 1 }; vkCmdCopyBufferToImage(c, place.buffer, r.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b); int w = im.width, h = im.height;
    for (int l = 1; l < levels; l++) {
        Vk::Change(c, r.image, Vk::kTo, Vk::kFrom, kColorAspect, l - 1); VkImageBlit x{}; x.srcSubresource = { kColorAspect, (uint32_t)l - 1, 0, 1 }; x.dstSubresource = { kColorAspect, (uint32_t)l, 0, 1 }; x.srcOffsets[1] = { w, h, 1 }; w = std::max(w / 2, 1); h = std::max(h / 2, 1); x.dstOffsets[1] = { w, h, 1 };
        vkCmdBlitImage(c, r.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &x, VK_FILTER_LINEAR); Vk::Change(c, r.image, Vk::kFrom, Vk::kSampled, kColorAspect, l - 1);
    }
    Vk::Change(c, r.image, Vk::kTo, Vk::kSampled, kColorAspect, levels - 1); return r;
}
}

VkRenderPass Renderer::FlatPass() { MakePasses(); return passes[4]; }
void Renderer::BeginFlat(RenderTarget& t, const float* clear) { MakePasses(); Begin(clear ? clearFlat : passes[4], t.flat, t.width, t.height, { clear ? Color(clear[0], clear[1], clear[2], clear[3]) : VkClearValue{} }); }
void Renderer::EndFlat() { vkCmdEndRenderPass(Vk::Commands()); }
void Renderer::CopyBits(RenderTarget& t, VkImage to, int w, int h) {
    VkCommandBuffer c = Vk::Commands(); Vk::Change(c, t.resolved.image, Vk::kSampled, Vk::kFrom); Vk::Change(c, to, Vk::kTarget, Vk::kTo); VkImageCopy r{}; r.srcSubresource = r.dstSubresource = { kColorAspect, 0, 0, 1 }; r.extent = { (uint32_t)std::min(w, t.width), (uint32_t)std::min(h, t.height), 1 };
    vkCmdCopyImage(c, t.resolved.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r); Vk::Change(c, to, Vk::kTo, Vk::kTarget); Vk::Change(c, t.resolved.image, Vk::kFrom, Vk::kSampled);
}
void Renderer::Free(RenderTarget& t) { for (auto* i : { &t.resolved, &t.color, &t.depth, &t.spare, &t.flatDepth, &t.stencil }) Vk::Drop(*i); for (auto* f : { &t.main, &t.mainKeep, &t.mainSpare, &t.keepSpare, &t.flat, &t.spareFlat, &t.stencilOnly }) Vk::Drop(*f); t = {}; }
void Renderer::MakeFlat(RenderTarget& t, int w, int h) {
    MakePasses(); t.width = w; t.height = h; t.resolved = Vk::MakeImage(w, h, kColor, kPicture, kColorAspect); t.srv = t.resolved.view; t.flat = Frame(passes[4], { t.srv }, w, h); Vk::Change(Vk::Setup(), t.resolved.image, Vk::kNew, Vk::kSampled);
}
void Renderer::Resize(RenderTarget& t, int w, int h) {
    w = std::clamp(w, 8, 8192); h = std::clamp(h, 8, 8192); if (t.width == w && t.height == h) return; Free(t); MakeFlat(t, w, h);
    t.color = Vk::MakeImage(w, h, kColor, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, kColorAspect, kSamples); t.depth = Vk::MakeImage(w, h, Vk::Get().depthStencil, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, kBoth, kSamples); t.main = Frame(passes[1], { t.color.view, t.depth.view, t.srv }, w, h);
}

bool Renderer::Init(const Json& shaders) {
    MakePasses();
    for (const char* k : { "vs", "ps" }) if (auto* o = shaders.Find(k)) for (auto& m : o->obj) {      // "31,33:" and the code: the textures it reads, by binding
        Module x; const std::string& s = m.second.str; size_t colon = s.find(':'); if (colon == std::string::npos) continue; for (size_t i = 0; i < colon;) { x.textures.push_back((uint32_t)atoi(s.c_str() + i)); i = std::min(s.find(',', i), colon) + 1; }
        auto code = FromBase64(s.c_str() + colon + 1); if (code.size() < 5 || code[0] != 0x07230203) { LOG_ERROR("The shader %s is damaged", m.first.c_str()); continue; } VkShaderModuleCreateInfo i{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO }; i.codeSize = code.size() * 4; i.pCode = code.data();
        if (Vk::Ok(vkCreateShaderModule(Dev(), &i, nullptr, &x.module), "loading a shader")) modules[std::string(k) + ":" + m.first] = x;
    }
    if (modules.size() < 11) { LOG_ERROR("The game's shaders are missing"); return false; }
    for (int i = 0; i < 5; i++) {
        const bool wrap = i == Smooth || i == Pixelated; VkSamplerCreateInfo s{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO }; s.minFilter = i == Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; s.magFilter = i == Nearest || i == Pixelated ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; s.mipmapMode = wrap ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST; s.addressModeU = s.addressModeV = s.addressModeW = wrap ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; s.maxLod = wrap ? VK_LOD_CLAMP_NONE : 0;
        if (i == Compare) { s.compareEnable = VK_TRUE; s.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL; } if (i == Smooth && Vk::Get().anisotropy) { s.anisotropyEnable = VK_TRUE; s.maxAnisotropy = 8; } if (!Vk::Ok(vkCreateSampler(Dev(), &s, nullptr, &samplers[i]), "making a sampler")) return false;
    }
    shadowMap = Vk::MakeImage(kShadowSize, kShadowSize, Vk::Get().shadow, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT); if (!shadowMap.view) return false; shadowFrame = Frame(passes[0], { shadowMap.view }, kShadowSize, kShadowSize); Vk::Change(Vk::Setup(), shadowMap.image, Vk::kNew, { VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT }, VK_IMAGE_ASPECT_DEPTH_BIT);
    Image one; one.width = one.height = 1; one.rgba.assign(4, 255); white = LoadTexture(one, kColor); return white.view && Vk::Problem().empty();
}
VkPipeline Renderer::Make(Program& p, const State& s) {
    VkPipelineShaderStageCreateInfo stage[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } }; stage[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stage[0].module = p.vs->module; stage[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stage[1].module = p.ps->module; stage[0].pName = stage[1].pName = "main";
    const int columns[] = { 3, 5, 2, 0 }; VkVertexInputBindingDescription vb{ 0, (uint32_t)columns[p.kind] * 16, p.kind == MeshKind ? VK_VERTEX_INPUT_RATE_VERTEX : VK_VERTEX_INPUT_RATE_INSTANCE }; VkVertexInputAttributeDescription va[5]; for (uint32_t i = 0; i < 5; i++) va[i] = { i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16 };
    VkPipelineVertexInputStateCreateInfo v{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO }; if (p.kind != FullKind) { v.vertexBindingDescriptionCount = 1; v.pVertexBindingDescriptions = &vb; v.vertexAttributeDescriptionCount = (uint32_t)columns[p.kind]; v.pVertexAttributeDescriptions = va; }
    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO }; ia.topology = p.kind == LineKind ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO }; vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo r{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO }; r.lineWidth = 1; if (s.pass == ShadowPass) { r.depthBiasEnable = VK_TRUE; r.depthBiasSlopeFactor = 1.5f; } VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO }; ms.rasterizationSamples = s.pass == MainPass || s.pass == KeepPass ? kSamples : VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo d{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO }; d.depthTestEnable = s.test; d.depthWriteEnable = s.test && s.write; d.depthCompareOp = s.behind ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_LESS_OR_EQUAL; d.stencilTestEnable = s.stencil != Surface::NoStencil; const bool writes = s.stencil == Surface::StencilWrite || s.stencil == Surface::StencilWriteInvisible;
    d.front.failOp = d.front.depthFailOp = VK_STENCIL_OP_KEEP; d.front.passOp = writes ? VK_STENCIL_OP_REPLACE : VK_STENCIL_OP_KEEP; d.front.compareOp = s.stencil == Surface::StencilInside ? VK_COMPARE_OP_EQUAL : s.stencil == Surface::StencilOutside ? VK_COMPARE_OP_NOT_EQUAL : VK_COMPARE_OP_ALWAYS; d.front.compareMask = 0xFF; d.front.writeMask = writes ? 0xFF : 0; d.back = d.front;
    VkPipelineColorBlendAttachmentState b{}; b.colorWriteMask = s.colors ? 15 : 0; b.blendEnable = s.blend != 0; b.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; b.dstColorBlendFactor = s.blend == 2 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; b.srcAlphaBlendFactor = s.blend == 2 ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE; b.dstAlphaBlendFactor = s.blend == 2 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; if (s.blend == 3) { b.srcColorBlendFactor = b.srcAlphaBlendFactor = VK_BLEND_FACTOR_CONSTANT_COLOR; b.dstColorBlendFactor = b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; }
    VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO }; cb.attachmentCount = s.pass == ShadowPass ? 0 : 1; cb.pAttachments = &b; const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_BLEND_CONSTANTS }; VkPipelineDynamicStateCreateInfo dy{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO }; dy.dynamicStateCount = 4; dy.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo i{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO }; i.stageCount = 2; i.pStages = stage; i.pVertexInputState = &v; i.pInputAssemblyState = &ia; i.pViewportState = &vp; i.pRasterizationState = &r; i.pMultisampleState = &ms; i.pDepthStencilState = &d; i.pColorBlendState = &cb; i.pDynamicState = &dy; i.layout = p.layout; i.renderPass = passes[s.pass];
    VkPipeline x = VK_NULL_HANDLE; Vk::Ok(vkCreateGraphicsPipelines(Dev(), VK_NULL_HANDLE, 1, &i, nullptr, &x), "preparing a shader"); return x;
}
bool Renderer::Use(const std::string& vs, const std::string& ps, const State& s) {
    auto f = programs.find(vs + "+" + ps); if (f == programs.end()) {
        f = programs.emplace(vs + "+" + ps, Program()).first; auto& p = f->second; auto v = modules.find("vs:" + vs), q = modules.find("ps:" + ps); if (v == modules.end() || q == modules.end()) return false; p.vs = &v->second; p.ps = &q->second; p.kind = vs == "sprite" ? SpriteKind : vs == "line" ? LineKind : vs == "full" ? FullKind : MeshKind;
        std::vector<VkDescriptorSetLayoutBinding> b; for (uint32_t i = 0; i < 3; i++) b.push_back({ i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr }); for (uint32_t t : p.ps->textures) b.push_back({ t, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
        VkDescriptorSetLayoutCreateInfo i{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; i.bindingCount = (uint32_t)b.size(); i.pBindings = b.data(); if (!Vk::Ok(vkCreateDescriptorSetLayout(Dev(), &i, nullptr, &p.set), "preparing a shader")) return false;
        VkPipelineLayoutCreateInfo l{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; l.setLayoutCount = 1; l.pSetLayouts = &p.set; p.ok = Vk::Ok(vkCreatePipelineLayout(Dev(), &l, nullptr, &p.layout), "preparing a shader");
    }
    program = &f->second; if (!program->ok) return false; const uint32_t key = s.pass | s.blend << 3 | s.stencil << 5 | s.colors << 8 | s.test << 9 | s.write << 10 | s.behind << 11; auto e = program->pipelines.find(key); if (e == program->pipelines.end()) e = program->pipelines.emplace(key, Make(*program, s)).first;
    if (!e->second) return false; vkCmdBindPipeline(Vk::Commands(), VK_PIPELINE_BIND_POINT_GRAPHICS, e->second); return true;
}
void Renderer::Flush(bool pixelated) {      // hands the constants and textures to the program in use
    VkDescriptorSet set = Vk::Set(program->set); if (!set) return; VkDescriptorBufferInfo b[3]; VkDescriptorImageInfo im[24]; VkWriteDescriptorSet w[27]; uint32_t n = 0;
    for (uint32_t i = 0; i < 3; i++) { b[i] = { constants[i].buffer, constants[i].offset, constantSize[i] }; w[n] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; w[n].dstSet = set; w[n].dstBinding = i; w[n].descriptorCount = 1; w[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w[n++].pBufferInfo = &b[i]; }
    for (uint32_t x : program->ps->textures) {
        const uint32_t t = (x - 3) / 3, s = (x - 3) % 3; if (t >= 10 || n >= 27) continue; const Bound v = bound[t].view ? bound[t] : Bound{ white.view, false }; auto& i = im[n - 3]; i = { samplers[t == 4 || t == 5 ? Nearest : s == 0 ? Compare : s == 2 ? Clamp : pixelated ? Pixelated : Smooth], v.view, v.depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        w[n] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; w[n].dstSet = set; w[n].dstBinding = x; w[n].descriptorCount = 1; w[n].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[n++].pImageInfo = &i;
    }
    vkUpdateDescriptorSets(Dev(), n, w, 0, nullptr); vkCmdBindDescriptorSets(Vk::Commands(), VK_PIPELINE_BIND_POINT_GRAPHICS, program->layout, 0, 1, &set, 0, nullptr);
}
void Renderer::Constants(int binding, const void* data, size_t size) { constants[binding] = Vk::Upload(data, size); constantSize[binding] = size; }
TextureView Renderer::Texture(const std::string& name) {
    if (name.empty()) return {}; if (name[0] == '@') { auto p = pictures.find(name); return p == pictures.end() ? TextureView() : p->second; } auto f = textures.find(name); if (f != textures.end()) return f->second; TextureView v; Image im;
    if (Assets::SafeName(name) && LoadImageFile(Assets::Root() + "/textures/" + name, im)) { v.width = im.width; v.height = im.height; v.color = LoadTexture(im, VK_FORMAT_R8G8B8A8_SRGB).view; v.raw = LoadTexture(im, kColor).view; } else LOG_ERROR("Texture '%s' could not be read", name.c_str());
    return textures[name] = v;
}
const Surface& Renderer::Visible(const DrawItem& it) {
    const Surface& s = it.material->Look(); bool lost = !s.texture.empty() && s.texture[0] != '@' && !Texture(s.texture).color;
    if (!lost && !s.shader.empty()) lost = !Shaders::Find(s.shader) || !Has(s.shader + (Clipped(s) ? "|clipped" : "") + (it.particles ? "|sprite" : "")); return lost ? Materials::Missing() : s;
}
const Renderer::Slot& Renderer::Cut(size_t index, const DrawItem& it, const Camera4& cam) {
    if (index >= slots.size()) slots.resize(index + 1); auto& s = slots[index]; Vec4 ana = cam.basis.Col(3), n; for (int c = 0; c < 4; c++) n[c] = Dot(it.world.m.Col(c), ana); float d = Dot(ana, it.world.t - cam.pos);
    if (s.mesh != it.mesh || s.version != it.mesh->version || Length(n - s.normal) * it.mesh->radius + std::fabs(d - s.offset) >= 2e-5f) { Slice(*it.mesh, n, d, s.vertices); s.mesh = it.mesh; s.version = it.mesh->version; s.normal = n; s.offset = d; s.batch = 0; }
    if (s.batch != Vk::Batch() && !s.vertices.empty()) { s.place = Vk::Upload(s.vertices.data(), s.vertices.size() * sizeof(Vertex4), 16); s.batch = Vk::Batch(); } return s;
}
void Renderer::SetObject(const DrawItem& it, const Camera4& cam, const Surface* m, const float wire[4], const Vec4& color) {
    TextureView image, bump; if (m) { image = Texture(m->texture); bump = Texture(m->normalMap); bound[1] = { image.color }; bound[2] = { bump.raw }; } ObjectData o = Object(it, cam, m, image.color != VK_NULL_HANDLE, bump.raw != VK_NULL_HANDLE, wire, color); Constants(1, &o, sizeof o);
}
void Renderer::BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear) {
    auto* info = Shaders::Find(shader); if (!info) return; PropertyData data; std::vector<std::string> names; Properties(*info, values, linear, data, names); Constants(2, &data, sizeof data); for (size_t i = 0; i < names.size() && i < Shaders::kMaxTextures; i++) { auto v = Texture(names[i]); bound[6 + i] = { linear ? v.color : v.raw }; }
}
void Renderer::DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m, State s) {
    static std::vector<SpriteData> list; Sprites(it, cam, m, list); if (list.empty() || !Use("sprite", m.shader.empty() ? Clipped(m) ? "spriteClipped" : "sprite" : m.shader + (Clipped(m) ? "|clipped" : "") + "|sprite", s)) return;
    Flush(m.pixelated); auto p = Vk::Upload(list.data(), list.size() * sizeof(SpriteData), 16); if (!p.buffer) return; vkCmdBindVertexBuffers(Vk::Commands(), 0, 1, &p.buffer, &p.offset); vkCmdDraw(Vk::Commands(), 6, (uint32_t)list.size(), 0, 0);
}
void Renderer::ApplyEffects(RenderTarget& t, const RenderOptions& opt, const std::vector<int>& stencils) {
    // Stencil values are turned into an image, one at a time, as for browsers.
    VkCommandBuffer c = Vk::Commands(); Begin(passes[3], t.stencilOnly, t.width, t.height, { Color(0, 0, 0, 0), Depth() }); State s; s.pass = StencilPass; s.blend = 3; s.stencil = Surface::StencilInside; s.test = s.write = false;
    if (!stencils.empty() && Use("full", "white", s)) { Flush(false); for (int v : stencils) { const float f = v / 255.0f, k[4] = { f, f, f, f }; vkCmdSetBlendConstants(c, k); vkCmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, (uint32_t)v); vkCmdDraw(c, 3, 1, 0, 0); } } vkCmdEndRenderPass(c);
    State e; e.pass = FlatPassId; e.test = e.write = false;
    for (auto* x : opt.effects) {
        if (x->shader.empty() || !Shaders::Find(x->shader) || !Has(x->shader)) continue; BindProperties(x->shader, x->properties, false); bound[3] = { t.srv }; bound[4] = { t.flatDepth.depthView, true }; bound[5] = { t.stencil.view };
        Begin(clearFlat, t.spareFlat, t.width, t.height, { Color(0, 0, 0, 1) }); const bool drawn = Use("full", x->shader, e); if (drawn) { Flush(false); vkCmdDraw(c, 3, 1, 0, 0); } vkCmdEndRenderPass(c); if (!drawn) continue;
        std::swap(t.resolved, t.spare); std::swap(t.flat, t.spareFlat); std::swap(t.main, t.mainSpare); std::swap(t.mainKeep, t.keepSpare); t.srv = t.resolved.view;
    }
}

void Renderer::Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& given) {
    if (!t.main) return; RenderOptions opt = given; opt.effects = Effects(scene); const bool keep = !opt.effects.empty();
    if (keep && !t.mainKeep) {
        const int w = t.width, h = t.height; const VkFormat ds = Vk::Get().depthStencil; t.spare = Vk::MakeImage(w, h, kColor, kPicture, kColorAspect); Vk::Change(Vk::Setup(), t.spare.image, Vk::kNew, Vk::kSampled); t.spareFlat = Frame(passes[4], { t.spare.view }, w, h); t.flatDepth = Vk::MakeImage(w, h, ds, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, kBoth);
        t.stencil = Vk::MakeImage(w, h, VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, kColorAspect); t.stencilOnly = Frame(passes[3], { t.stencil.view, t.flatDepth.view }, w, h); t.mainKeep = Frame(passes[2], { t.color.view, t.depth.view, t.srv, t.flatDepth.view }, w, h);
        t.keepSpare = Frame(passes[2], { t.color.view, t.depth.view, t.spare.view, t.flatDepth.view }, w, h); t.mainSpare = Frame(passes[1], { t.color.view, t.depth.view, t.spare.view }, w, h);
    }
    auto items = Seen(scene, cam, opt, (float)t.width / std::max(t.height, 1)); auto lights = Lights(scene); stats = {}; bool useShadow; FrameData f = Frame(cam, t.width, t.height, lights, scene.env, opt, useShadow); Constants(0, &f, sizeof f); static const ObjectData noObject{}; static const PropertyData noProperties{}; Constants(1, &noObject, sizeof noObject); Constants(2, &noProperties, sizeof noProperties);
    const float noWire[4] = { 0, 1, 1, 1 }; for (auto& b : bound) b = {}; bound[0] = { shadowMap.view, true }; VkCommandBuffer c = Vk::Commands();
    auto drawSlice = [&](const Slot& s) { if (!s.place.buffer) return; vkCmdBindVertexBuffers(c, 0, 1, &s.place.buffer, &s.place.offset); vkCmdDraw(c, (uint32_t)s.vertices.size(), 1, 0, 0); };
    if (useShadow && !opt.keepShadows) {
        Begin(passes[0], shadowFrame, kShadowSize, kShadowSize, { Depth() }); State s; s.pass = ShadowPass;
        if (Use("shadow", "nothing", s)) for (size_t i = 0; i < items.size(); i++) if (CastsShadow(items[i], cam)) { auto& cut = Cut(items[i].cut, items[i], cam); if (cut.vertices.empty()) continue; SetObject(items[i], cam, nullptr, noWire, {}); Flush(false); drawSlice(cut); } vkCmdEndRenderPass(c);
    }
    const Pass pass = keep ? KeepPass : MainPass; Begin(passes[pass], keep ? t.mainKeep : t.main, t.width, t.height, { Color(opt.background.x, opt.background.y, opt.background.z, opt.background.w), Depth(), Depth(), Depth() }); State plain; plain.pass = pass;
    if (opt.sky) { State s = plain; s.test = s.write = false; if (Use("full", "sky", s)) { Flush(false); vkCmdDraw(c, 3, 1, 0, 0); } }
    std::vector<Entry> list; std::vector<int> stencils; for (auto& it : items) { if (!it.material || (!it.particles && !InSlice(it, cam)) || cam.ToView(it.world.t).z < -it.worldRadius) { stats.culled++; continue; } if (SliceBox b; it.mesh && !it.particles && !InPicture(it, cam, f.proj, b)) { stats.culled++; continue; } list.push_back(MakeEntry(it, Visible(it), cam)); } Order(list); bool front = false;
    for (auto& e : list) {
        const Surface& m = *e.s; const bool hidden = m.stencil == Surface::StencilWriteInvisible, writes = hidden || m.stencil == Surface::StencilWrite, behind = m.depth == Surface::OnlyBehind, top = m.depth == Surface::AlwaysOnTop; if (writes && std::find(stencils.begin(), stencils.end(), m.stencilValue) == stencils.end()) stencils.push_back(m.stencilValue);
        State s = plain; s.blend = !m.SeeThrough() ? 0 : m.blend == Surface::Additive ? 2 : 1; s.colors = !hidden && m.depth != Surface::HidesOnly; s.write = !m.SeeThrough() && !behind && !hidden; s.behind = behind; s.stencil = m.stencil; if (m.stencil != Surface::NoStencil) vkCmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, (uint32_t)m.stencilValue);
        if (top != front) { front = top; VkViewport v{ 0, 0, (float)t.width, (float)t.height, 0, top ? 0.05f : 1 }; vkCmdSetViewport(c, 0, 1, &v); } SetObject(*e.it, cam, &m, noWire, {}); if (!m.shader.empty()) BindProperties(m.shader, m.shaderProperties, true); stats.drawn++;
        if (e.it->particles) { DrawParticles(*e.it, cam, m, s); continue; } auto& cut = Cut(e.it->cut, *e.it, cam); if (cut.vertices.empty() || !Use("mesh", m.shader.empty() ? Clipped(m) ? "clipped" : "solid" : m.shader + (Clipped(m) ? "|clipped" : ""), s)) continue; Flush(m.pixelated); drawSlice(cut); stats.tetrahedra += (int)cut.vertices.size() / 3;
    }
    if (front) { VkViewport v{ 0, 0, (float)t.width, (float)t.height, 0, 1 }; vkCmdSetViewport(c, 0, 1, &v); } State s = plain; s.blend = 1; s.write = false;
    if (opt.ghostOpacity > 0.001f && Use("line", "line", s)) for (auto& it : items) {
        if (!it.mesh || !it.outline || !it.ghost || it.mesh->edges.empty() || it.mesh->name == "Terrain" || std::fabs(cam.ToView(it.world.t).w) - it.worldRadius > opt.ghostRange) continue; const size_t n = it.mesh->edges.size() / 2;
        Settle(*it.mesh); auto& l = lines[it.mesh]; if (l.first != Vk::Batch()) l = { Vk::Batch(), Vk::Upload(it.mesh->edges.data(), n * 32, 16) }; if (!l.second.buffer) continue; const float p[4] = { 0, std::max(it.worldRadius * 2, 0.01f), opt.ghostRange, 1 }; SetObject(it, cam, nullptr, p, { -1, 0, 0, opt.ghostOpacity }); Flush(false); vkCmdBindVertexBuffers(c, 0, 1, &l.second.buffer, &l.second.offset); vkCmdDraw(c, 4, (uint32_t)n, 0, 0);
    }
    vkCmdEndRenderPass(c); if (keep) ApplyEffects(t, opt, stencils);
}
