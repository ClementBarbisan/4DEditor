#include "Vulkan.h"
#include "Log.h"
#include <algorithm>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#define X(n) PFN_vk##n vk##n = nullptr;
VK_INSTANCE_FUNCTIONS(X) VK_DEVICE_FUNCTIONS(X)
#undef X

namespace {
constexpr int kBatches = 4; constexpr VkDeviceSize kChunk = 4 << 20;
struct Chunk { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkDeviceSize size = 0; uint8_t* data = nullptr; };
struct BatchData { VkCommandBuffer main = nullptr, setup = nullptr; VkFence fence = VK_NULL_HANDLE; bool sent = false; std::vector<VkDescriptorPool> pools; size_t pool = 0; std::vector<Chunk> chunks; size_t chunk = 0; VkDeviceSize at = 0; std::vector<std::function<void()>> later; };
Vk::Core core; VkCommandPool commandPool = VK_NULL_HANDLE; BatchData batches[kBatches]; int current = 0; bool recording = false; uint64_t serial = 1; std::string problem; VkPhysicalDeviceMemoryProperties memory;

int MemoryType(uint32_t allowed, VkMemoryPropertyFlags want) { for (uint32_t i = 0; i < memory.memoryTypeCount; i++) if (allowed >> i & 1 && (memory.memoryTypes[i].propertyFlags & want) == want) return (int)i; return -1; }
Chunk MakeChunk(VkDeviceSize size, VkBufferUsageFlags usage, bool read = false) {
    Chunk c; c.size = size; VkBufferCreateInfo b{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; b.size = size; b.usage = usage; if (!Vk::Ok(vkCreateBuffer(core.device, &b, nullptr, &c.buffer), "making a buffer")) return {};
    VkMemoryRequirements r; vkGetBufferMemoryRequirements(core.device, c.buffer, &r); const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT; int t = MemoryType(r.memoryTypeBits, host | (read ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0)); if (t < 0) t = MemoryType(r.memoryTypeBits, host);
    VkMemoryAllocateInfo a{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; a.allocationSize = r.size; a.memoryTypeIndex = (uint32_t)std::max(t, 0);
    if (!Vk::Ok(vkAllocateMemory(core.device, &a, nullptr, &c.memory), "reserving memory") || !Vk::Ok(vkBindBufferMemory(core.device, c.buffer, c.memory, 0), "reserving memory") || !Vk::Ok(vkMapMemory(core.device, c.memory, 0, VK_WHOLE_SIZE, 0, (void**)&c.data), "opening memory")) return {}; return c;
}
void FreeChunk(Chunk& c) { vkDestroyBuffer(core.device, c.buffer, nullptr); vkFreeMemory(core.device, c.memory, nullptr); c = {}; }
void Finish(BatchData& b) {      // waits until the GPU is done with it
    if (!b.sent) return; Vk::Ok(vkWaitForFences(core.device, 1, &b.fence, VK_TRUE, ~0ull), "waiting for the graphics card"); vkResetFences(core.device, 1, &b.fence); b.sent = false; for (auto& f : b.later) f(); b.later.clear();
}
void Open() {
    if (recording) return; auto& b = batches[current]; Finish(b); for (size_t i = 0; i < b.pools.size() && i <= b.pool; i++) vkResetDescriptorPool(core.device, b.pools[i], 0);
    for (size_t i = 0; i < b.chunks.size();) if (b.chunks[i].size > kChunk) { FreeChunk(b.chunks[i]); b.chunks.erase(b.chunks.begin() + i); } else i++;       // large ones were for textures
    b.pool = b.chunk = 0; b.at = 0; VkCommandBufferBeginInfo i{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; i.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; for (VkCommandBuffer c : { b.setup, b.main }) { vkResetCommandBuffer(c, 0); Vk::Ok(vkBeginCommandBuffer(c, &i), "starting a batch"); } recording = true;
}
bool Usable(VkPhysicalDevice d, uint32_t& family) {
    uint32_t n = 0; vkEnumerateDeviceExtensionProperties(d, nullptr, &n, nullptr); std::vector<VkExtensionProperties> e(n); vkEnumerateDeviceExtensionProperties(d, nullptr, &n, e.data()); auto has = [&](const char* x) { for (auto& p : e) if (!strcmp(p.extensionName, x)) return true; return false; };
    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(d, &p); if (p.apiVersion < VK_API_VERSION_1_1 || !has(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME) || !has(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME)) return false;
    n = 0; vkGetPhysicalDeviceQueueFamilyProperties(d, &n, nullptr); std::vector<VkQueueFamilyProperties> q(n); vkGetPhysicalDeviceQueueFamilyProperties(d, &n, q.data()); for (uint32_t i = 0; i < n; i++) if (q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { family = i; return true; } return false;
}
}
Vk::Core& Vk::Get() { return core; }
bool Vk::Ready() { return core.device != nullptr; }
const std::string& Vk::Problem() { return problem; }
uint64_t Vk::Batch() { return serial; }
bool Vk::Ok(VkResult r, const char* what) { if (r >= 0) return true; std::string m = std::string(what) + " failed (Vulkan error " + std::to_string((int)r) + ")"; if (problem.empty()) problem = m; LOG_ERROR("%s", m.c_str()); return false; }

bool Vk::Start(bool window, const Hooks* hooks, std::string& error) {
    if (core.device) return true;
#ifdef _WIN32
    HMODULE lib = LoadLibraryW(L"vulkan-1.dll"); core.proc = lib ? (PFN_vkGetInstanceProcAddr)GetProcAddress(lib, "vkGetInstanceProcAddr") : nullptr; const char* surface = "VK_KHR_win32_surface";
#else
    void* lib = dlopen("libvulkan.so", RTLD_NOW); core.proc = lib ? (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr") : nullptr; const char* surface = "VK_KHR_android_surface";
#endif
    if (!core.proc) { error = "Vulkan is not installed. Update the graphics driver."; return false; }
    VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO }; app.pApplicationName = app.pEngineName = "4DSpace"; app.apiVersion = VK_API_VERSION_1_1; const char* names[] = { "VK_KHR_surface", surface }; VkInstanceCreateInfo ii{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ii.pApplicationInfo = &app; ii.enabledExtensionCount = window ? 2 : 0; ii.ppEnabledExtensionNames = names;
    const char* checks = "VK_LAYER_KHRONOS_validation";
#ifdef VK_CHECKS
    ii.enabledLayerCount = 1; ii.ppEnabledLayerNames = &checks;
#else
    (void)checks;
#endif
    auto create = (PFN_vkCreateInstance)core.proc(nullptr, "vkCreateInstance"); VkResult r = !create ? VK_ERROR_INITIALIZATION_FAILED : hooks ? hooks->instance(core.proc, ii, core.instance) : create(&ii, nullptr, &core.instance); if (r != VK_SUCCESS) { error = "Vulkan could not be started (error " + std::to_string((int)r) + ")"; return false; }
#define X(n) if (!(vk##n = (PFN_vk##n)core.proc(core.instance, "vk" #n))) { error = "Vulkan lacks vk" #n; return false; }
    VK_INSTANCE_FUNCTIONS(X)
#undef X
    if (hooks) { core.gpu = hooks->pick(core.instance); if (!core.gpu || !Usable(core.gpu, core.family)) { error = "the headset's graphics card lacks something this renderer needs"; return false; } }
    else {
        uint32_t n = 0; vkEnumeratePhysicalDevices(core.instance, &n, nullptr); std::vector<VkPhysicalDevice> all(n); vkEnumeratePhysicalDevices(core.instance, &n, all.data()); int best = -1;
        for (auto d : all) { uint32_t f = 0; if (!Usable(d, f)) continue; VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(d, &p); int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 1 : 0; if (score > best) { best = score; core.gpu = d; core.family = f; } }
        if (best < 0) { error = "no graphics card with Vulkan 1.1 was found"; return false; }
    }
    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(core.gpu, &p); core.name = p.deviceName; vkGetPhysicalDeviceMemoryProperties(core.gpu, &memory); VkPhysicalDeviceFeatures have, use{}; vkGetPhysicalDeviceFeatures(core.gpu, &have); use.samplerAnisotropy = have.samplerAnisotropy; core.anisotropy = have.samplerAnisotropy;
    auto format = [&](std::initializer_list<VkFormat> list, VkFormatFeatureFlags want) { for (VkFormat f : list) { VkFormatProperties x; vkGetPhysicalDeviceFormatProperties(core.gpu, f, &x); if ((x.optimalTilingFeatures & want) == want) return f; } return VK_FORMAT_UNDEFINED; }; const VkFormatFeatureFlags depth = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    core.depthStencil = format({ VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT }, depth); core.shadow = format({ VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM }, depth | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT); if (!core.depthStencil || !core.shadow) { error = "the graphics card lacks a depth format"; return false; }
    const float one = 1; VkDeviceQueueCreateInfo q{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO }; q.queueFamilyIndex = core.family; q.queueCount = 1; q.pQueuePriorities = &one; const char* ext[] = { VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME, VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME, "VK_KHR_swapchain" };
    VkDeviceCreateInfo di{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO }; di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &q; di.enabledExtensionCount = window ? 3 : 2; di.ppEnabledExtensionNames = ext; di.pEnabledFeatures = &use; r = hooks ? hooks->device(core.proc, core.gpu, di, core.device) : vkCreateDevice(core.gpu, &di, nullptr, &core.device); if (r != VK_SUCCESS) { core.device = nullptr; error = "Vulkan could not use the graphics card (error " + std::to_string((int)r) + ")"; return false; }
#define X(n) if (!(vk##n = (PFN_vk##n)vkGetDeviceProcAddr(core.device, "vk" #n))) { error = "Vulkan lacks vk" #n; return false; }
    VK_DEVICE_FUNCTIONS(X)
#undef X
    vkGetDeviceQueue(core.device, core.family, 0, &core.queue); VkCommandPoolCreateInfo ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; ci.queueFamilyIndex = core.family; if (!Ok(vkCreateCommandPool(core.device, &ci, nullptr, &commandPool), "making command buffers")) { error = problem; return false; }
    for (auto& b : batches) { VkCommandBufferAllocateInfo a{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; a.commandPool = commandPool; a.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; a.commandBufferCount = 2; VkCommandBuffer c[2]; VkFenceCreateInfo f{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; if (!Ok(vkAllocateCommandBuffers(core.device, &a, c), "making command buffers") || !Ok(vkCreateFence(core.device, &f, nullptr, &b.fence), "making a fence")) { error = problem; return false; } b.setup = c[0]; b.main = c[1]; }
    LOG_INFO("Vulkan on %s", p.deviceName); return true;
}
void Vk::Stop() { if (core.device) { Submit(); vkDeviceWaitIdle(core.device); for (auto& b : batches) Finish(b); } }      // the rest goes with the program

VkCommandBuffer Vk::Commands() { Open(); return batches[current].main; }
VkCommandBuffer Vk::Setup() { Open(); return batches[current].setup; }
void Vk::Later(std::function<void()> f) { Open(); batches[current].later.push_back(std::move(f)); }
Vk::Place Vk::Upload(const void* data, size_t size, size_t align) {
    Open(); auto& b = batches[current]; b.at = (b.at + align - 1) / align * align;
    while (b.chunk < b.chunks.size() && b.at + size > b.chunks[b.chunk].size) { b.chunk++; b.at = 0; }
    if (b.chunk >= b.chunks.size()) { Chunk c = MakeChunk(std::max((VkDeviceSize)size, kChunk), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT); if (!c.data) return {}; b.chunks.push_back(c); b.chunk = b.chunks.size() - 1; b.at = 0; }
    auto& c = b.chunks[b.chunk]; memcpy(c.data + b.at, data, size); Place p{ c.buffer, b.at }; b.at += size; return p;
}
VkDescriptorSet Vk::Set(VkDescriptorSetLayout layout) {
    Open(); auto& b = batches[current]; VkDescriptorSet s = VK_NULL_HANDLE; VkDescriptorSetAllocateInfo a{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; a.descriptorSetCount = 1; a.pSetLayouts = &layout;
    for (int k = 0; k < 2; k++) {
        if (b.pool >= b.pools.size()) { const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 768 }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1536 } }; VkDescriptorPoolCreateInfo i{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; i.maxSets = 256; i.poolSizeCount = 2; i.pPoolSizes = sizes; VkDescriptorPool p; if (!Ok(vkCreateDescriptorPool(core.device, &i, nullptr, &p), "making descriptors")) return s; b.pools.push_back(p); }
        a.descriptorPool = b.pools[b.pool]; if (vkAllocateDescriptorSets(core.device, &a, &s) == VK_SUCCESS) return s; b.pool++;
    }
    Ok(VK_ERROR_OUT_OF_POOL_MEMORY, "making descriptors"); return VK_NULL_HANDLE;
}
void Vk::Submit(VkSemaphore wait, VkSemaphore signal) {
    if (!recording) { if (!wait && !signal) return; Open(); } auto& b = batches[current]; vkEndCommandBuffer(b.setup); Ok(vkEndCommandBuffer(b.main), "recording a batch"); const VkCommandBuffer c[] = { b.setup, b.main }; const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo s{ VK_STRUCTURE_TYPE_SUBMIT_INFO }; s.commandBufferCount = 2; s.pCommandBuffers = c; s.waitSemaphoreCount = wait ? 1 : 0; s.pWaitSemaphores = &wait; s.pWaitDstStageMask = &stage; s.signalSemaphoreCount = signal ? 1 : 0; s.pSignalSemaphores = &signal;
    b.sent = Ok(vkQueueSubmit(core.queue, 1, &s, b.fence), "sending work to the graphics card"); recording = false; serial++; current = (current + 1) % kBatches;
}

Vk::Image Vk::MakeImage(int w, int h, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, VkSampleCountFlagBits samples, int levels) {
    Image r; VkImageCreateInfo i{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; i.imageType = VK_IMAGE_TYPE_2D; i.format = format; i.extent = { (uint32_t)w, (uint32_t)h, 1 }; i.mipLevels = (uint32_t)levels; i.arrayLayers = 1; i.samples = samples; i.usage = usage; if (!Ok(vkCreateImage(core.device, &i, nullptr, &r.image), "making an image")) return {};
    VkMemoryRequirements m; vkGetImageMemoryRequirements(core.device, r.image, &m); int t = usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT ? MemoryType(m.memoryTypeBits, VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) : -1; if (t < 0) t = MemoryType(m.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); if (t < 0) t = MemoryType(m.memoryTypeBits, 0);
    VkMemoryAllocateInfo a{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; a.allocationSize = m.size; a.memoryTypeIndex = (uint32_t)std::max(t, 0); if (!Ok(vkAllocateMemory(core.device, &a, nullptr, &r.memory), "reserving memory for an image") || !Ok(vkBindImageMemory(core.device, r.image, r.memory, 0), "reserving memory for an image")) return {};
    VkImageViewCreateInfo v{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; v.image = r.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = format; v.subresourceRange = { aspect, 0, (uint32_t)levels, 0, 1 }; Ok(vkCreateImageView(core.device, &v, nullptr, &r.view), "making an image");
    if (aspect & VK_IMAGE_ASPECT_DEPTH_BIT) { v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; Ok(vkCreateImageView(core.device, &v, nullptr, &r.depthView), "making an image"); } return r;
}
void Vk::Drop(Image& i) { if (i.image) { Image c = i; Later([c] { vkDestroyImageView(core.device, c.view, nullptr); vkDestroyImageView(core.device, c.depthView, nullptr); vkDestroyImage(core.device, c.image, nullptr); vkFreeMemory(core.device, c.memory, nullptr); }); } i = {}; }
void Vk::Drop(VkFramebuffer& f) { if (f) { VkFramebuffer c = f; Later([c] { vkDestroyFramebuffer(core.device, c, nullptr); }); } f = VK_NULL_HANDLE; }
void Vk::Change(VkCommandBuffer c, VkImage image, Use from, Use to, VkImageAspectFlags aspect, int level, int levels) {
    VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; b.srcAccessMask = from.access; b.dstAccessMask = to.access; b.oldLayout = from.layout; b.newLayout = to.layout; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.image = image; b.subresourceRange = { aspect, (uint32_t)level, (uint32_t)levels, 0, 1 }; vkCmdPipelineBarrier(c, from.stage, to.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}
bool Vk::Read(VkImage image, int w, int h, std::vector<uint8_t>& rgba) {
    Chunk c = MakeChunk((VkDeviceSize)w * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true); if (!c.data) return false; VkCommandBuffer cmd = Commands(); Change(cmd, image, kSampled, kFrom); VkBufferImageCopy r{}; r.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; r.imageExtent = { (uint32_t)w, (uint32_t)h, 1 };
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c.buffer, 1, &r); Change(cmd, image, kFrom, kSampled); VkMemoryBarrier m{ VK_STRUCTURE_TYPE_MEMORY_BARRIER }; m.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; m.dstAccessMask = VK_ACCESS_HOST_READ_BIT; vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
    Submit(); vkQueueWaitIdle(core.queue); rgba.assign(c.data, c.data + (size_t)w * h * 4); FreeChunk(c); return true;
}
