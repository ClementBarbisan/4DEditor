// A small OpenXR runtime without a headset. It follows the rules that matter for real ones (order of calls, session
// states, swapchain use) and reports the first one that is broken, so automated runs can check the VR code.
#include <algorithm>
#include <windows.h>
#ifdef ENGINE_VULKAN
#include "../engine/Vulkan.h"
#define XR_USE_GRAPHICS_API_VULKAN
#define GRAPHICS_EXTENSION XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME
#else
#include <d3d11.h>
#include <wrl/client.h>
#define XR_USE_GRAPHICS_API_D3D11
#define GRAPHICS_EXTENSION XR_KHR_D3D11_ENABLE_EXTENSION_NAME
#endif
#include <cmath>
#include <cstring>
#include <map>
#include "Simulated.h"
#include "../engine/VR.h"
#include <openxr/openxr_platform.h>

namespace {
#ifdef ENGINE_VULKAN
using SimImage = Vk::Image; struct SimDevice { VkDevice device = nullptr; void Reset() { device = nullptr; } } device;
#else
using Microsoft::WRL::ComPtr; using SimImage = ComPtr<ID3D11Texture2D>; ComPtr<ID3D11Device> device;
#endif
struct SimAction { std::string name; XrActionType type; };
struct SimSpace { int kind = 0, hand = 0, w = 0; };                    // 0 room, 1 head, 2 hand, 3 part of the room
struct SimChain { std::vector<SimImage> images; uint32_t next = 0; bool acquired = false, waited = false, released = false; int w = 0, h = 0; };
SimulatedReport report; std::map<std::string, float> input; std::vector<std::string> paths; std::vector<XrSessionState> events; int stage = 0; bool begun = false, waitedFrame = false, inFrame = false, attached = false, bound = false; XrTime clockTime = 1; std::vector<XrEventDataBuffer> others; bool roomLayer = false, roomPlays = false, scanned = false, layerShown = false; XrAsyncRequestIdFB lastRequest = 0;

XrResult Bad(const char* why, XrResult r = XR_ERROR_CALL_ORDER_INVALID) { if (report.problem.empty()) report.problem = why; return r; }
float In(const std::string& n) { auto i = input.find(n); return i == input.end() ? 0 : i->second; }
XrPosef Turned(float x, float y, float z, float yaw, float pitch) {     // degrees: right and up
    float a = -yaw * 0.00872665f, b = pitch * 0.00872665f; return { { std::cos(a) * std::sin(b), std::sin(a) * std::cos(b), -std::sin(a) * std::sin(b), std::cos(a) * std::cos(b) }, { x, y, z } };
}
XrPosef Head() { return Turned(In("hx"), In("hy"), In("hz"), In("hyaw"), In("hpitch")); }
int HandOf(XrPath p) { return p && p <= paths.size() && paths[(size_t)p - 1] == "/user/hand/right" ? 1 : 0; }
template <class T> XrResult Fill(uint32_t cap, uint32_t* n, T* out, const std::vector<T>& all) { *n = (uint32_t)all.size(); if (!cap) return XR_SUCCESS; if (cap < *n) return XR_ERROR_SIZE_INSUFFICIENT; std::copy(all.begin(), all.end(), out); return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL EnumerateInstanceExtensionProperties(const char*, uint32_t cap, uint32_t* n, XrExtensionProperties* p) { const char* all[] = { GRAPHICS_EXTENSION, XR_EXT_HAND_TRACKING_EXTENSION_NAME, XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME, XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME, XR_FB_PASSTHROUGH_EXTENSION_NAME, XR_FB_SPATIAL_ENTITY_EXTENSION_NAME, XR_FB_SPATIAL_ENTITY_QUERY_EXTENSION_NAME, XR_FB_SPATIAL_ENTITY_STORAGE_EXTENSION_NAME, XR_FB_SCENE_EXTENSION_NAME, XR_FB_SCENE_CAPTURE_EXTENSION_NAME }; *n = (uint32_t)std::size(all); if (cap && cap < *n) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; cap && i < *n; i++) { strcpy_s(p[i].extensionName, all[i]); p[i].extensionVersion = 9; } return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreateInstance(const XrInstanceCreateInfo* i, XrInstance* out) {
    report = {}; events.clear(); stage = 0; begun = waitedFrame = inFrame = attached = bound = false; others.clear(); roomLayer = roomPlays = scanned = false; *out = (XrInstance)1; if (paths.empty()) paths.push_back("/none");
    std::map<std::string, float> start{ { "lpx", -0.22f }, { "lpy", -0.3f }, { "lpz", -0.4f }, { "rpx", 0.22f }, { "rpy", -0.3f }, { "rpz", -0.4f } }; for (auto& s : start) input.insert(s);
    return i->enabledExtensionCount && !strcmp(i->enabledExtensionNames[0], GRAPHICS_EXTENSION) ? XR_SUCCESS : Bad("the graphics extension was not enabled", XR_ERROR_EXTENSION_NOT_PRESENT);
}
XRAPI_ATTR XrResult XRAPI_CALL DestroyInstance(XrInstance) { device.Reset(); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetInstanceProperties(XrInstance, XrInstanceProperties* p) { strcpy_s(p->runtimeName, "Simulated runtime"); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetSystem(XrInstance, const XrSystemGetInfo*, XrSystemId* id) { *id = 1; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetSystemProperties(XrInstance, XrSystemId, XrSystemProperties* p) {
    strcpy_s(p->systemName, "Simulated headset"); for (auto* x = (XrBaseOutStructure*)p->next; x; x = x->next) if (x->type == XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT) ((XrSystemHandTrackingPropertiesEXT*)x)->supportsHandTracking = XR_TRUE; else if (x->type == XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB) ((XrSystemPassthroughPropertiesFB*)x)->supportsPassthrough = XR_TRUE; return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL ResultToString(XrInstance, XrResult r, char* b) { sprintf_s(b, XR_MAX_RESULT_STRING_SIZE, "result %d", (int)r); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL StringToPath(XrInstance, const char* s, XrPath* p) {
    for (size_t i = 0; i < paths.size(); i++) if (paths[i] == s) { *p = i + 1; return XR_SUCCESS; }
    if (*s != '/') return Bad("a path does not start with /", XR_ERROR_PATH_FORMAT_INVALID); paths.push_back(s); *p = paths.size(); return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL PathToString(XrInstance, XrPath, uint32_t, uint32_t*, char*) { return XR_ERROR_PATH_INVALID; }
#ifdef ENGINE_VULKAN
bool asked = false;
XRAPI_ATTR XrResult XRAPI_CALL GetRequirements(XrInstance, XrSystemId, XrGraphicsRequirementsVulkan2KHR* r) { r->minApiVersionSupported = XR_MAKE_VERSION(1, 0, 0); r->maxApiVersionSupported = XR_MAKE_VERSION(1, 3, 0); asked = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MakeInstance(XrInstance, const XrVulkanInstanceCreateInfoKHR* i, VkInstance* out, VkResult* r) { if (!asked) return Bad("Vulkan was started before asking for the requirements"); *r = ((PFN_vkCreateInstance)i->pfnGetInstanceProcAddr(nullptr, "vkCreateInstance"))(i->vulkanCreateInfo, i->vulkanAllocator, out); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL PickDevice(XrInstance, const XrVulkanGraphicsDeviceGetInfoKHR* i, VkPhysicalDevice* p) { uint32_t n = 1; return vkEnumeratePhysicalDevices(i->vulkanInstance, &n, p) >= 0 && n ? XR_SUCCESS : XR_ERROR_RUNTIME_FAILURE; }
XRAPI_ATTR XrResult XRAPI_CALL MakeDevice(XrInstance, const XrVulkanDeviceCreateInfoKHR* i, VkDevice* out, VkResult* r) { *r = vkCreateDevice(i->vulkanPhysicalDevice, i->vulkanCreateInfo, i->vulkanAllocator, out); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreateSession(XrInstance, const XrSessionCreateInfo* i, XrSession* s) {
    auto* b = (const XrGraphicsBindingVulkan2KHR*)i->next; if (!asked || !b || b->type != XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR || !b->instance || !b->physicalDevice || !b->device) return Bad("no Vulkan device was given", XR_ERROR_GRAPHICS_DEVICE_INVALID); device.device = b->device;
#else
XRAPI_ATTR XrResult XRAPI_CALL GetRequirements(XrInstance, XrSystemId, XrGraphicsRequirementsD3D11KHR* r) { r->minFeatureLevel = D3D_FEATURE_LEVEL_11_0; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreateSession(XrInstance, const XrSessionCreateInfo* i, XrSession* s) {
    auto* b = (const XrGraphicsBindingD3D11KHR*)i->next; if (!b || b->type != XR_TYPE_GRAPHICS_BINDING_D3D11_KHR || !b->device) return Bad("no Direct3D device was given", XR_ERROR_GRAPHICS_DEVICE_INVALID);
    device = b->device;
#endif
    events = { XR_SESSION_STATE_IDLE, XR_SESSION_STATE_READY }; *s = (XrSession)1; return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL DestroySession(XrSession) { return inFrame ? Bad("the session was destroyed inside a frame") : XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL BeginSession(XrSession, const XrSessionBeginInfo*) { if (begun) return Bad("the session was begun twice"); begun = true; events.insert(events.end(), { XR_SESSION_STATE_SYNCHRONIZED, XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_FOCUSED }); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL EndSession(XrSession) { begun = false; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL RequestExitSession(XrSession) { events.push_back(XR_SESSION_STATE_STOPPING); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL PollEvent(XrInstance, XrEventDataBuffer* e) {
    if (events.empty() && !others.empty()) { *e = others[0]; others.erase(others.begin()); return XR_SUCCESS; }
    if (events.empty()) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged c{ XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED }; c.session = (XrSession)1; c.state = events[0]; events.erase(events.begin()); memcpy(e, &c, sizeof c); return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL CreateReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo* i, XrSpace* s) { *s = (XrSpace)new SimSpace{ i->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_VIEW ? 1 : 0, 0 }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreateActionSpace(XrSession, const XrActionSpaceCreateInfo* i, XrSpace* s) { if (((SimAction*)i->action)->type != XR_ACTION_TYPE_POSE_INPUT) return Bad("a space was made from an action that is no pose", XR_ERROR_ACTION_TYPE_MISMATCH); *s = (XrSpace)new SimSpace{ 2, HandOf(i->subactionPath) }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL DestroySpace(XrSpace s) { delete (SimSpace*)s; return XR_SUCCESS; }
// ---- the room: passthrough and the scan. "noroom 1": the player has not scanned it yet.
XRAPI_ATTR XrResult XRAPI_CALL CreatePassthroughFB(XrSession, const XrPassthroughCreateInfoFB* i, XrPassthroughFB* p) { roomPlays = i->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; *p = (XrPassthroughFB)1; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL PassthroughStartFB(XrPassthroughFB) { roomPlays = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL PassthroughPauseFB(XrPassthroughFB) { roomPlays = false; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreatePassthroughLayerFB(XrSession, const XrPassthroughLayerCreateInfoFB* i, XrPassthroughLayerFB* l) { if (!i->passthrough || i->purpose != XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB) return Bad("the passthrough layer is incomplete", XR_ERROR_VALIDATION_FAILURE); roomLayer = true; *l = (XrPassthroughLayerFB)1; return XR_SUCCESS; }
template <class T> void Event(T e) { XrEventDataBuffer b{}; memcpy(&b, &e, sizeof e); others.push_back(b); }
const VR::RoomPart& PartAt(XrSpace s) { return VR::TestRoom()[((SimSpace*)s)->hand]; }
XrResult LocatePart(const SimSpace& k, XrSpaceLocation* l) {
    if (k.w < 1) { l->locationFlags = 0; return Bad("a part of the room was located before that was switched on", XR_ERROR_SPACE_COMPONENT_NOT_ENABLED_FB); }
    auto& p = VR::TestRoom()[k.hand]; double m[3][3]; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m[i][j] = p.pose.rot[i][j] * ((i == 2) != (j == 2) ? -1 : 1);     // z the other way around
    double q[4], t = m[0][0] + m[1][1] + m[2][2]; if (t > 0) { double u = std::sqrt(t + 1) * 2; q[3] = u / 4; q[0] = (m[2][1] - m[1][2]) / u; q[1] = (m[0][2] - m[2][0]) / u; q[2] = (m[1][0] - m[0][1]) / u; }
    else { int i = m[1][1] > m[0][0] ? 1 : 0; if (m[2][2] > m[i][i]) i = 2; int j = (i + 1) % 3, o = (j + 1) % 3; double u = std::sqrt(std::max(0.0, m[i][i] - m[j][j] - m[o][o] + 1)) * 2; q[i] = u / 4; q[3] = (m[o][j] - m[j][o]) / u; q[j] = (m[j][i] + m[i][j]) / u; q[o] = (m[o][i] + m[i][o]) / u; }
    Vec4 at = p.pose.pos - p.pose.rot.Col(2) * (p.size.z / 2); l->locationFlags = 15; l->pose = { { (float)q[0], (float)q[1], (float)q[2], (float)q[3] }, { at.x, at.y, -at.z } }; return XR_SUCCESS;     // furniture hangs down from the middle of its top
}
XRAPI_ATTR XrResult XRAPI_CALL QuerySpacesFB(XrSession, const XrSpaceQueryInfoBaseHeaderFB* i, XrAsyncRequestIdFB* id) {
    auto* q = (const XrSpaceQueryInfoFB*)i; auto* f = (const XrSpaceComponentFilterInfoFB*)q->filter; if (q->type != XR_TYPE_SPACE_QUERY_INFO_FB || !f || f->type != XR_TYPE_SPACE_COMPONENT_FILTER_INFO_FB || !q->maxResultCount) return Bad("the room was asked for in a wrong way", XR_ERROR_VALIDATION_FAILURE);
    *id = ++lastRequest; if (In("noroom") < 1 || scanned) { XrEventDataSpaceQueryResultsAvailableFB e{ XR_TYPE_EVENT_DATA_SPACE_QUERY_RESULTS_AVAILABLE_FB }; e.requestId = *id; Event(e); } XrEventDataSpaceQueryCompleteFB d{ XR_TYPE_EVENT_DATA_SPACE_QUERY_COMPLETE_FB }; d.requestId = *id; Event(d); return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL RetrieveSpaceQueryResultsFB(XrSession, XrAsyncRequestIdFB, XrSpaceQueryResultsFB* r) {
    r->resultCountOutput = (uint32_t)VR::TestRoom().size(); if (!r->resultCapacityInput) return XR_SUCCESS; if (r->resultCapacityInput < r->resultCountOutput) return XR_ERROR_SIZE_INSUFFICIENT; for (uint32_t i = 0; i < r->resultCountOutput; i++) r->results[i].space = (XrSpace)new SimSpace{ 3, (int)i }; return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL GetSpaceComponentStatusFB(XrSpace s, XrSpaceComponentTypeFB t, XrSpaceComponentStatusFB* r) { const bool box = PartAt(s).size.z > 0; r->changePending = XR_FALSE; r->enabled = t == XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB ? ((SimSpace*)s)->w > 0 : t == XR_SPACE_COMPONENT_TYPE_BOUNDED_3D_FB ? box : t == XR_SPACE_COMPONENT_TYPE_BOUNDED_2D_FB || t == XR_SPACE_COMPONENT_TYPE_SEMANTIC_LABELS_FB; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL SetSpaceComponentStatusFB(XrSpace s, const XrSpaceComponentStatusSetInfoFB* i, XrAsyncRequestIdFB* id) { if (i->componentType == XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB) ((SimSpace*)s)->w = i->enabled; *id = ++lastRequest; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetSpaceBoundingBox2DFB(XrSession, XrSpace s, XrRect2Df* r) { auto& z = PartAt(s).size; *r = { { -z.x / 2, -z.y / 2 }, { z.x, z.y } }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetSpaceBoundingBox3DFB(XrSession, XrSpace s, XrRect3DfFB* r) { auto& z = PartAt(s).size; if (z.z <= 0) return Bad("a flat part was asked for its volume", XR_ERROR_SPACE_COMPONENT_NOT_ENABLED_FB); *r = { { -z.x / 2, -z.y / 2, -z.z }, { z.x, z.y, z.z } }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetSpaceSemanticLabelsFB(XrSession, XrSpace s, XrSemanticLabelsFB* l) { auto& t = PartAt(s).label; l->bufferCountOutput = (uint32_t)t.size(); if (!l->bufferCapacityInput) return XR_SUCCESS; if (l->bufferCapacityInput < t.size()) return XR_ERROR_SIZE_INSUFFICIENT; memcpy(l->buffer, t.data(), t.size()); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL RequestSceneCaptureFB(XrSession, const XrSceneCaptureRequestInfoFB*, XrAsyncRequestIdFB* id) { *id = ++lastRequest; scanned = true; XrEventDataSceneCaptureCompleteFB e{ XR_TYPE_EVENT_DATA_SCENE_CAPTURE_COMPLETE_FB }; e.requestId = *id; Event(e); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL LocateSpace(XrSpace s, XrSpace, XrTime t, XrSpaceLocation* l) {
    if (t <= 0) return Bad("a pose was asked for without a time", XR_ERROR_TIME_INVALID); auto* k = (SimSpace*)s; if (k->kind == 3) return LocatePart(*k, l); l->locationFlags = 15; const std::string h = k->hand ? "r" : "l";
    l->pose = k->kind == 1 ? Head() : k->kind == 2 ? Turned(In(h + "px"), In(h + "py"), In(h + "pz"), In(h + "yaw"), In(h + "pitch")) : Turned(0, 0, 0, 0, 0); return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL CreateHandTrackerEXT(XrSession, const XrHandTrackerCreateInfoEXT* i, XrHandTrackerEXT* t) { if (i->hand != XR_HAND_LEFT_EXT && i->hand != XR_HAND_RIGHT_EXT) return Bad("a hand tracker needs a hand", XR_ERROR_VALIDATION_FAILURE); *t = (XrHandTrackerEXT)(size_t)i->hand; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL LocateHandJointsEXT(XrHandTrackerEXT t, const XrHandJointsLocateInfoEXT* i, XrHandJointLocationsEXT* l) {      // lbare 1: the left hand is seen; lpinch 0 to 1 with lfinger 0 to 3; lfist 0 to 1
    if (i->time <= 0 || !i->baseSpace || l->jointCount != XR_HAND_JOINT_COUNT_EXT || !l->jointLocations) return Bad("hand joints were asked for in a wrong way", XR_ERROR_VALIDATION_FAILURE);
    const int hand = (int)(size_t)t - 1; const std::string h = hand ? "r" : "l"; l->isActive = In(h + "bare") > 0; if (!l->isActive) return XR_SUCCESS; float j[26][3]; SimulatedHand(hand, (int)In(h + "finger"), In(h + "pinch"), In(h + "fist"), j);
    XrPosef p = Turned(In(h + "px"), In(h + "py"), In(h + "pz"), In(h + "yaw"), In(h + "pitch")); const auto& q = p.orientation;
    for (int k = 0; k < 26; k++) {
        float x = j[k][0], y = j[k][1], z = -j[k][2], cx = q.y * z - q.z * y, cy = q.z * x - q.x * z, cz = q.x * y - q.y * x; auto& o = l->jointLocations[k]; o.locationFlags = 15; o.radius = k < 2 ? 0.02f : 0.008f; o.pose = p;     // v + 2w(q x v) + 2 q x (q x v)
        o.pose.position.x += x + 2 * (q.w * cx + q.y * cz - q.z * cy); o.pose.position.y += y + 2 * (q.w * cy + q.z * cx - q.x * cz); o.pose.position.z += z + 2 * (q.w * cz + q.x * cy - q.y * cx);
    }
    for (auto* x = (XrBaseOutStructure*)l->next; x; x = x->next) if (x->type == XR_TYPE_HAND_TRACKING_AIM_STATE_FB) ((XrHandTrackingAimStateFB*)x)->status = In(h + "system") > 0 ? XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB : XR_HAND_TRACKING_AIM_COMPUTED_BIT_FB;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL LocateViews(XrSession, const XrViewLocateInfo*, XrViewState* s, uint32_t cap, uint32_t* n, XrView* v) {
    *n = 2; if (cap < 2) return XR_SUCCESS; s->viewStateFlags = 15; XrPosef h = Head(); float yaw = In("hyaw") * 0.0174533f;
    for (int e = 0; e < 2; e++) { float o = e ? 0.032f : -0.032f; v[e].pose = h; v[e].pose.position.x += o * std::cos(yaw); v[e].pose.position.z += o * std::sin(yaw); v[e].fov = e ? XrFovf{ -0.69f, 0.84f, 0.77f, -0.85f } : XrFovf{ -0.84f, 0.69f, 0.77f, -0.85f }; }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL EnumerateViewConfigurationViews(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t cap, uint32_t* n, XrViewConfigurationView* v) { *n = 2; if (cap >= 2) for (int e = 0; e < 2; e++) { v[e].recommendedImageRectWidth = 800; v[e].recommendedImageRectHeight = 880; v[e].recommendedSwapchainSampleCount = 1; } return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL EnumerateEnvironmentBlendModes(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t cap, uint32_t* n, XrEnvironmentBlendMode* m) { return Fill(cap, n, m, { XR_ENVIRONMENT_BLEND_MODE_OPAQUE }); }
#ifdef ENGINE_VULKAN
constexpr int64_t kFormat = VK_FORMAT_R8G8B8A8_SRGB; constexpr XrStructureType kImageType = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR; using SimSwapImage = XrSwapchainImageVulkan2KHR;
bool MakeSimImage(int w, int h, SimImage& out) { out = Vk::MakeImage(w, h, (VkFormat)kFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT); Vk::Change(Vk::Setup(), out.image, Vk::kNew, Vk::kTarget); return out.view != VK_NULL_HANDLE; }
void Give(SimSwapImage& to, SimImage& from) { to.image = from.image; } void FreeSimImage(SimImage& i) { Vk::Drop(i); }
#else
constexpr int64_t kFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; constexpr XrStructureType kImageType = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR; using SimSwapImage = XrSwapchainImageD3D11KHR;
bool MakeSimImage(int w, int h, SimImage& out) { D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; return SUCCEEDED(device->CreateTexture2D(&d, nullptr, &out)); }
void Give(SimSwapImage& to, SimImage& from) { to.texture = from.Get(); } void FreeSimImage(SimImage& i) { i.Reset(); }
#endif
XRAPI_ATTR XrResult XRAPI_CALL EnumerateSwapchainFormats(XrSession, uint32_t cap, uint32_t* n, int64_t* f) { return Fill(cap, n, f, { kFormat }); }
XRAPI_ATTR XrResult XRAPI_CALL CreateSwapchain(XrSession, const XrSwapchainCreateInfo* i, XrSwapchain* out) {
    auto* c = new SimChain; c->w = i->width; c->h = i->height;
    c->images.resize(3); for (auto& t : c->images) if (!MakeSimImage(c->w, c->h, t)) return XR_ERROR_RUNTIME_FAILURE; *out = (XrSwapchain)c; return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL DestroySwapchain(XrSwapchain c) { for (auto& i : ((SimChain*)c)->images) FreeSimImage(i); delete (SimChain*)c; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL EnumerateSwapchainImages(XrSwapchain s, uint32_t cap, uint32_t* n, XrSwapchainImageBaseHeader* p) { auto* c = (SimChain*)s; *n = 3; if (cap >= 3) for (int i = 0; i < 3; i++) { auto& m = ((SimSwapImage*)p)[i]; if (m.type != kImageType) return Bad("wrong type of swapchain image", XR_ERROR_VALIDATION_FAILURE); Give(m, c->images[i]); } return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL AcquireSwapchainImage(XrSwapchain s, const XrSwapchainImageAcquireInfo*, uint32_t* i) { auto* c = (SimChain*)s; if (c->acquired) return Bad("an image was acquired twice"); c->acquired = true; *i = c->next; c->next = (c->next + 1) % 3; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL WaitSwapchainImage(XrSwapchain s, const XrSwapchainImageWaitInfo*) { auto* c = (SimChain*)s; if (!c->acquired) return Bad("waited for an image that was not acquired"); c->waited = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL ReleaseSwapchainImage(XrSwapchain s, const XrSwapchainImageReleaseInfo*) { auto* c = (SimChain*)s; if (!c->waited) return Bad("an image was released before waiting for it"); c->acquired = c->waited = false; c->released = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL WaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* f) { if (!begun || waitedFrame) return Bad("xrWaitFrame at the wrong time"); waitedFrame = true; clockTime += 13888889; f->predictedDisplayTime = clockTime; f->predictedDisplayPeriod = 13888889; f->shouldRender = stage++ > 0; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL BeginFrame(XrSession, const XrFrameBeginInfo*) { if (!waitedFrame || inFrame) return Bad("xrBeginFrame at the wrong time"); waitedFrame = false; inFrame = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL EndFrame(XrSession, const XrFrameEndInfo* i) {
    if (!inFrame) return Bad("xrEndFrame at the wrong time"); inFrame = false; report.frames++; if (i->displayTime != clockTime) return Bad("the frame has a different time than the one it was made for", XR_ERROR_TIME_INVALID);
    auto check = [](const XrSwapchainSubImage& s) { auto* c = (SimChain*)s.swapchain; return c && c->released && !c->acquired && s.imageRect.extent.width == c->w && s.imageRect.extent.height == c->h; };
    layerShown = false; for (uint32_t k = 0; k < i->layerCount; k++) {
        if (i->layers[k]->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB) { layerShown = true; report.rooms++; if (k || !roomPlays || !roomLayer || !((const XrCompositionLayerPassthroughFB*)i->layers[k])->layerHandle) return Bad("the real room is not ready or not behind the scene", XR_ERROR_LAYER_INVALID); continue; }
        if (i->layers[k]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) { auto* p = (const XrCompositionLayerProjection*)i->layers[k]; report.layers++; if (layerShown && !(p->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT)) return Bad("the scene covers the real room", XR_ERROR_LAYER_INVALID); if (p->viewCount != 2 || !p->space || !check(p->views[0].subImage) || !check(p->views[1].subImage)) return Bad("the images of the eyes are incomplete", XR_ERROR_LAYER_INVALID); }
        else if (i->layers[k]->type == XR_TYPE_COMPOSITION_LAYER_QUAD) { auto* q = (const XrCompositionLayerQuad*)i->layers[k]; report.quads++; auto& o = q->pose.orientation; if (!check(q->subImage) || std::fabs(o.x * o.x + o.y * o.y + o.z * o.z + o.w * o.w - 1) > 0.01f) return Bad("the text panel is incomplete", XR_ERROR_POSE_INVALID); }
    }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL CreateActionSet(XrInstance, const XrActionSetCreateInfo*, XrActionSet* s) { *s = (XrActionSet)1; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL DestroyActionSet(XrActionSet) { return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL CreateAction(XrActionSet, const XrActionCreateInfo* i, XrAction* a) { if (attached) return Bad("an action was made after attaching"); *a = (XrAction)new SimAction{ i->actionName, i->actionType }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL SuggestInteractionProfileBindings(XrInstance, const XrInteractionProfileSuggestedBinding* s) {
    if (attached) return Bad("bindings were suggested after attaching"); bound = true;
    for (uint32_t i = 0; i < s->countSuggestedBindings; i++) { const std::string& p = paths[(size_t)s->suggestedBindings[i].binding - 1]; auto* a = (SimAction*)s->suggestedBindings[i].action; bool pose = p.size() > 5 && p.substr(p.size() - 5) == "/pose"; if (!a || pose != (a->type == XR_ACTION_TYPE_POSE_INPUT) || (p.find("/output/") != std::string::npos) != (a->type == XR_ACTION_TYPE_VIBRATION_OUTPUT)) return Bad("a control does not fit its action", XR_ERROR_PATH_UNSUPPORTED); }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL AttachSessionActionSets(XrSession, const XrSessionActionSetsAttachInfo*) { if (attached || !bound) return Bad("the controls were attached at the wrong time"); attached = true; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL SyncActions(XrSession, const XrActionsSyncInfo*) { return attached ? XR_SUCCESS : Bad("the controls were read before attaching them", XR_ERROR_ACTIONSET_NOT_ATTACHED); }
float Value(const XrActionStateGetInfo* i, const char* left, const char* right) { return In(HandOf(i->subactionPath) ? right : left); }
XRAPI_ATTR XrResult XRAPI_CALL GetActionStateBoolean(XrSession, const XrActionStateGetInfo* i, XrActionStateBoolean* s) {
    const std::string& n = ((SimAction*)i->action)->name; float v = n == "primary" ? Value(i, "x", "a") : n == "secondary" ? Value(i, "y", "b") : n == "stick_click" ? Value(i, "ls", "rs") : n == "menu" ? Value(i, "menu", "none") : 0; s->isActive = XR_TRUE; s->currentState = v > 0.5f; return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL GetActionStateFloat(XrSession, const XrActionStateGetInfo* i, XrActionStateFloat* s) { s->isActive = XR_TRUE; s->currentState = ((SimAction*)i->action)->name == "trigger" ? Value(i, "lt", "rt") : Value(i, "lg", "rg"); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetActionStateVector2f(XrSession, const XrActionStateGetInfo* i, XrActionStateVector2f* s) { s->isActive = XR_TRUE; s->currentState = { Value(i, "lx", "rx"), Value(i, "ly", "ry") }; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetActionStatePose(XrSession, const XrActionStateGetInfo*, XrActionStatePose* s) { s->isActive = XR_TRUE; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL ApplyHapticFeedback(XrSession, const XrHapticActionInfo*, const XrHapticBaseHeader* h) { auto* v = (const XrHapticVibration*)h; return v->amplitude < 0 || v->amplitude > 1 ? Bad("a vibration is out of range", XR_ERROR_VALIDATION_FAILURE) : XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL GetCurrentInteractionProfile(XrSession, XrPath, XrInteractionProfileState* s) { s->interactionProfile = XR_NULL_PATH; return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL GetProc(XrInstance, const char* name, PFN_xrVoidFunction* f) {
#define F(n) { "xr" #n, (PFN_xrVoidFunction)n }
    static const std::map<std::string, PFN_xrVoidFunction> all = { F(EnumerateInstanceExtensionProperties), F(CreateInstance), F(DestroyInstance), F(GetInstanceProperties), F(GetSystem), F(GetSystemProperties), F(ResultToString), F(StringToPath), F(PathToString),
#ifdef ENGINE_VULKAN
        { "xrGetVulkanGraphicsRequirements2KHR", (PFN_xrVoidFunction)GetRequirements }, { "xrCreateVulkanInstanceKHR", (PFN_xrVoidFunction)MakeInstance }, { "xrGetVulkanGraphicsDevice2KHR", (PFN_xrVoidFunction)PickDevice }, { "xrCreateVulkanDeviceKHR", (PFN_xrVoidFunction)MakeDevice },
#else
        { "xrGetD3D11GraphicsRequirementsKHR", (PFN_xrVoidFunction)GetRequirements },
#endif
        F(CreateSession), F(DestroySession), F(BeginSession), F(EndSession), F(RequestExitSession), F(PollEvent), F(CreateReferenceSpace), F(CreateActionSpace), F(DestroySpace), F(LocateSpace), F(LocateViews),
        F(EnumerateViewConfigurationViews), F(EnumerateEnvironmentBlendModes), F(EnumerateSwapchainFormats), F(CreateSwapchain), F(DestroySwapchain), F(EnumerateSwapchainImages), F(AcquireSwapchainImage), F(WaitSwapchainImage), F(ReleaseSwapchainImage), F(WaitFrame), F(BeginFrame), F(EndFrame),
        F(CreateActionSet), F(DestroyActionSet), F(CreateAction), F(SuggestInteractionProfileBindings), F(AttachSessionActionSets), F(SyncActions), F(GetActionStateBoolean), F(GetActionStateFloat), F(GetActionStateVector2f), F(GetActionStatePose), F(ApplyHapticFeedback), F(GetCurrentInteractionProfile), F(CreatePassthroughFB), F(PassthroughStartFB), F(PassthroughPauseFB), F(CreatePassthroughLayerFB), F(QuerySpacesFB), F(RetrieveSpaceQueryResultsFB), F(GetSpaceComponentStatusFB), F(SetSpaceComponentStatusFB), F(GetSpaceBoundingBox2DFB), F(GetSpaceBoundingBox3DFB), F(GetSpaceSemanticLabelsFB), F(RequestSceneCaptureFB), F(CreateHandTrackerEXT), F(LocateHandJointsEXT) };
#undef F
    auto i = all.find(name); *f = i == all.end() ? nullptr : i->second; return *f ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}
}
void SimulatedHand(int hand, int finger, float pinch, float fist, float j[26][3]) {
    const float s = hand ? -1.0f : 1.0f; auto set = [&](int k, float x, float y, float z) { j[k][0] = x * s; j[k][1] = y; j[k][2] = z; }; set(0, 0, 0, 0); set(1, 0, 0, -0.05f);
    for (int f = 0; f < 4; f++) {              // the thumb is on the right of the left hand
        const float x = 0.03f - 0.02f * f, bend = std::max(fist, f == finger ? pinch * 0.45f : 0.0f) * 1.45f, l[] = { 0.04f, 0.025f, 0.02f }; const int k = 6 + 5 * f; float y = 0, z = 0.035f; set(k, x, 0, -0.03f); set(k + 1, x, 0, z);
        for (int i = 0; i < 3; i++) { const float a = bend * (i + 1); y -= l[i] * std::sin(a); z += l[i] * std::cos(a); set(k + 2 + i, x, y, z); }
    }
    set(2, 0.025f, -0.01f, -0.035f); set(3, 0.045f, -0.015f, -0.005f); set(4, 0.055f, -0.02f, 0.025f); set(5, 0.06f, -0.02f, 0.05f);
    const int tip = 10 + 5 * std::clamp(finger, 0, 3); const float to[] = { j[tip][0], j[tip][1] - 0.012f, j[tip][2] }; for (int c = 0; c < 3; c++) { j[5][c] += (to[c] - j[5][c]) * pinch; j[4][c] = (j[3][c] + j[5][c]) * 0.5f; }
}
PFN_xrGetInstanceProcAddr SimulatedRuntime() { return GetProc; }
void SimulatedInput(const std::string& name, float value) { input[name] = value; }
const SimulatedReport& SimulatedResult() { return report; }
