// The Vulkan device and what the renderer needs around it: memory, uploads and submitting work. Vulkan is loaded while running.
#pragma once
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#define VK_INSTANCE_FUNCTIONS(X) X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceFeatures) X(GetPhysicalDeviceQueueFamilyProperties) X(GetPhysicalDeviceMemoryProperties) \
    X(GetPhysicalDeviceFormatProperties) X(EnumerateDeviceExtensionProperties) X(CreateDevice) X(GetDeviceProcAddr)
#define VK_DEVICE_FUNCTIONS(X) X(DestroyDevice) X(GetDeviceQueue) X(DeviceWaitIdle) X(QueueWaitIdle) X(QueueSubmit) X(CreateCommandPool) X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(ResetCommandBuffer) \
    X(CreateFence) X(WaitForFences) X(ResetFences) X(CreateSemaphore) X(DestroySemaphore) X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) X(DestroyImageView) X(CreateSampler) X(CreateFramebuffer) X(DestroyFramebuffer) X(CreateShaderModule) \
    X(CreateDescriptorSetLayout) X(CreateDescriptorPool) X(ResetDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreatePipelineLayout) X(CreateGraphicsPipelines) \
    X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdBindVertexBuffers) X(CmdDraw) X(CmdSetViewport) X(CmdSetScissor) X(CmdSetStencilReference) X(CmdSetBlendConstants) X(CmdPipelineBarrier) \
    X(CmdCopyImage) X(CmdBlitImage) X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdBeginRenderPass) X(CmdEndRenderPass) X(CreateRenderPass2KHR)
#define X(n) extern PFN_vk##n vk##n;
VK_INSTANCE_FUNCTIONS(X) VK_DEVICE_FUNCTIONS(X)
#undef X

namespace Vk {
// VR software wants to choose the graphics card and create the device itself.
struct Hooks {
    std::function<VkResult(PFN_vkGetInstanceProcAddr, const VkInstanceCreateInfo&, VkInstance&)> instance; std::function<VkPhysicalDevice(VkInstance)> pick;
    std::function<VkResult(PFN_vkGetInstanceProcAddr, VkPhysicalDevice, const VkDeviceCreateInfo&, VkDevice&)> device;
};
bool Start(bool window, const Hooks* hooks, std::string& error); void Stop(); bool Ready();
struct Core { PFN_vkGetInstanceProcAddr proc = nullptr; VkInstance instance = nullptr; VkPhysicalDevice gpu = nullptr; VkDevice device = nullptr; VkQueue queue = nullptr; uint32_t family = 0; VkFormat depthStencil = VK_FORMAT_UNDEFINED, shadow = VK_FORMAT_UNDEFINED; bool anisotropy = false; std::string name; };
Core& Get();
bool Ok(VkResult r, const char* what);         // logs a failure
const std::string& Problem();                  // the first thing that failed

struct Image { VkImage image = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE, depthView = VK_NULL_HANDLE; };      // depthView: without the stencil, for shaders
Image MakeImage(int w, int h, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, int levels = 1);
void Drop(Image& i); void Drop(VkFramebuffer& f);        // once the GPU is done with them

// Work is recorded in batches. What Upload and Sets return lives until the GPU has finished the current one.
VkCommandBuffer Commands(); VkCommandBuffer Setup();      // Setup runs before all of Commands, outside render passes
struct Place { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceSize offset = 0; }; Place Upload(const void* data, size_t size, size_t align = 256);
VkDescriptorSet Set(VkDescriptorSetLayout layout);
void Submit(VkSemaphore wait = VK_NULL_HANDLE, VkSemaphore signal = VK_NULL_HANDLE); uint64_t Batch();
void Later(std::function<void()> f);                      // when the GPU has finished the current batch

struct Use { VkImageLayout layout; VkPipelineStageFlags stage; VkAccessFlags access; };
constexpr Use kNew{ VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0 }, kSampled{ VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT }, kFrom{ VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT },
    kTo{ VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT }, kTarget{ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT };
void Change(VkCommandBuffer c, VkImage image, Use from, Use to, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT, int level = 0, int levels = 1);
bool Read(VkImage image, int w, int h, std::vector<uint8_t>& rgba);      // an RGBA picture that shaders can read; waits for the GPU
}
