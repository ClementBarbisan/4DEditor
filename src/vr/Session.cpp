#include "Session.h"
#include "../engine/Log.h"
#include "../engine/VR.h"
#define XR_NO_PROTOTYPES
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <filesystem>
#define XR_USE_PLATFORM_WIN32
#include "Simulated.h"
#else
#include <android_native_app_glue.h>
#include <dlfcn.h>
#define XR_USE_PLATFORM_ANDROID
#endif
#if defined(ENGINE_VULKAN)
#define XR_USE_GRAPHICS_API_VULKAN
#elif defined(_WIN32)
#define XR_USE_GRAPHICS_API_D3D11
#else
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#define XR_USE_GRAPHICS_API_OPENGL_ES
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>
#if defined(ENGINE_VULKAN)
using ChainImage = XrSwapchainImageVulkan2KHR; constexpr XrStructureType kChainImage = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR;
#elif defined(_WIN32)
using ChainImage = XrSwapchainImageD3D11KHR; constexpr XrStructureType kChainImage = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;
#else
using ChainImage = XrSwapchainImageOpenGLESKHR; constexpr XrStructureType kChainImage = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
#endif

namespace {
#define XR_FUNCTIONS(X) X(DestroyInstance) X(GetInstanceProperties) X(PollEvent) X(ResultToString) X(StringToPath) X(PathToString) X(GetSystem) X(GetSystemProperties) \
    X(EnumerateViewConfigurationViews) X(EnumerateEnvironmentBlendModes) X(CreateSession) X(DestroySession) X(BeginSession) X(EndSession) X(RequestExitSession) \
    X(CreateReferenceSpace) X(CreateActionSpace) X(DestroySpace) X(LocateSpace) X(LocateViews) X(EnumerateSwapchainFormats) X(CreateSwapchain) X(DestroySwapchain) \
    X(EnumerateSwapchainImages) X(AcquireSwapchainImage) X(WaitSwapchainImage) X(ReleaseSwapchainImage) X(WaitFrame) X(BeginFrame) X(EndFrame) \
    X(CreateActionSet) X(DestroyActionSet) X(CreateAction) X(SuggestInteractionProfileBindings) X(AttachSessionActionSets) X(SyncActions) \
    X(GetActionStateBoolean) X(GetActionStateFloat) X(GetActionStateVector2f) X(GetActionStatePose) X(ApplyHapticFeedback) X(GetCurrentInteractionProfile)
#define X(n) PFN_xr##n xr##n = nullptr;
XR_FUNCTIONS(X)
#undef X
// Parts of OpenXR that not every headset has.
#define XR_HAND_FUNCTIONS(X) X(CreateHandTrackerEXT) X(LocateHandJointsEXT)
#define X(n) PFN_xr##n xr##n = nullptr;
XR_HAND_FUNCTIONS(X)
#undef X
#define XR_PASSTHROUGH_FUNCTIONS(X) X(CreatePassthroughFB) X(PassthroughStartFB) X(PassthroughPauseFB) X(CreatePassthroughLayerFB)
#define X(n) PFN_xr##n xr##n = nullptr;
XR_PASSTHROUGH_FUNCTIONS(X)
#undef X
#define XR_ROOM_FUNCTIONS(X) X(QuerySpacesFB) X(RetrieveSpaceQueryResultsFB) X(GetSpaceComponentStatusFB) X(SetSpaceComponentStatusFB) X(GetSpaceBoundingBox2DFB) X(GetSpaceBoundingBox3DFB) X(GetSpaceSemanticLabelsFB)
#define X(n) PFN_xr##n xr##n = nullptr;
XR_ROOM_FUNCTIONS(X)
#undef X
PFN_xrRequestSceneCaptureFB xrRequestSceneCaptureFB = nullptr;
PFN_xrGetInstanceProcAddr getProc = nullptr;
struct RoomThing { XrSpace space; std::string label; Vec4 middle, size; };     // middle: from the anchor, in its axes

struct Chain {
    XrSwapchain handle = XR_NULL_HANDLE; int width = 0, height = 0;
    std::vector<ChainImage> images;
};
struct {
    XrInstance instance = XR_NULL_HANDLE; XrSystemId system = 0; XrSession session = XR_NULL_HANDLE; XrSpace local = XR_NULL_HANDLE, view = XR_NULL_HANDLE;
    XrSessionState state = XR_SESSION_STATE_UNKNOWN; bool running = false, inFrame = false, visible = false, rendered = false, lost = false, simulated = false; XrTime time = 0; XrEnvironmentBlendMode blend = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    Chain eyes[2], hud; RenderTarget targets[2], hudTarget; XrView views[2] = { { XR_TYPE_VIEW }, { XR_TYPE_VIEW } }; XrCompositionLayerProjectionView shown[2] = {};
    XrActionSet set = XR_NULL_HANDLE; XrAction grip = 0, aim = 0, trigger = 0, squeeze = 0, stick = 0, primary = 0, secondary = 0, stickClick = 0, menu = 0, buzz = 0; XrPath hands[2] = {}; XrSpace gripSpace[2] = {}, aimSpace[2] = {};
    bool hasHands = false, hasSource = false, hasGesture = false; XrHandTrackerEXT trackers[2] = {};
    bool hasPassthrough = false, canBlend = false, real = false, playing = false; XrPassthroughFB passthrough = XR_NULL_HANDLE; XrPassthroughLayerFB layer = XR_NULL_HANDLE;
    bool hudShown = false, hasRoom = false, asked = false; XrAsyncRequestIdFB query = 0, capture = 0; std::vector<RoomThing> things; int frame = 0;
#ifndef _WIN32
    android_app* app = nullptr; bool allowed = false, requested = false;
#endif
#if defined(_WIN32) && !defined(ENGINE_VULKAN)
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
#endif
} g;
std::vector<std::pair<int, std::pair<std::string, float>>> script;

std::string Why(XrResult r) {
    if (r == XR_ERROR_FORM_FACTOR_UNAVAILABLE) return "no headset is connected, or it is asleep";
    if (r == XR_ERROR_FORM_FACTOR_UNSUPPORTED) return "the VR software does not know a headset";
    if (r == XR_ERROR_RUNTIME_UNAVAILABLE) return "the VR software is not running";
    char b[XR_MAX_RESULT_STRING_SIZE] = ""; if (g.instance && xrResultToString) xrResultToString(g.instance, r, b); return *b ? b : "error " + std::to_string((int)r);
}
bool Ok(XrResult r, const char* what, std::string* error = nullptr) { if (XR_SUCCEEDED(r)) return true; std::string m = std::string(what) + ": " + Why(r); if (error) *error = m; else LOG_ERROR("VR: %s", m.c_str()); return false; }

// A plain picture without depth, for text.
void MakeFlatTarget(RenderTarget& t, int w, int h) {
#if defined(ENGINE_VULKAN)
    Renderer::MakeFlat(t, w, h);
#elif defined(_WIN32)
    D3D11_TEXTURE2D_DESC d{}; d.Width = t.width = w; d.Height = t.height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(g.dev->CreateTexture2D(&d, nullptr, &t.resolved))) { g.dev->CreateRenderTargetView(t.resolved.Get(), nullptr, &t.rtv); g.dev->CreateShaderResourceView(t.resolved.Get(), nullptr, &t.srv); }
#else
    t.width = w; t.height = h; glGenTextures(1, &t.srv); glBindTexture(GL_TEXTURE_2D, t.srv); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glGenFramebuffers(1, &t.resolvedFbo); glBindFramebuffer(GL_FRAMEBUFFER, t.resolvedFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.srv, 0); glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
}
// OpenXR is right-handed with z towards the player; here z points forward.
Vec4 FromXr(const XrVector3f& v) { return { v.x, v.y, -v.z, 0 }; }
Mat4 FromXr(const XrQuaternionf& q) {
    float x = q.x, y = q.y, z = q.z, w = q.w; Mat4 m;
    m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y - z * w); m[0][2] = -2 * (x * z + y * w);
    m[1][0] = 2 * (x * y + z * w); m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = -2 * (y * z - x * w);
    m[2][0] = -2 * (x * z - y * w); m[2][1] = -2 * (y * z + x * w); m[2][2] = 1 - 2 * (x * x + y * y);
    return m;
}

#ifdef _WIN32
// Finds the runtime that Windows is set to use and connects to it, as the OpenXR loader would.
bool LoadRuntime(bool simulated, std::string& error) {
    if (simulated) { getProc = SimulatedRuntime(); return true; }
    namespace fs = std::filesystem; wchar_t path[1024] = L""; DWORD size = sizeof path;
    if (!GetEnvironmentVariableW(L"XR_RUNTIME_JSON", path, 1024) && RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, path, &size)) { error = "no VR software is set up on this PC. Install Meta Horizon Link and set it as the active OpenXR runtime in its settings."; return false; }
    std::string text, e; Json j; fs::path file = path; if (!ReadTextFile(file.u8string(), text) || !Json::Parse(text, j, e)) { error = "the VR software's description could not be read: " + file.u8string(); return false; }
    auto* r = j.Find("runtime"); std::string lib = r && r->Find("library_path") ? r->Find("library_path")->StringOr("") : ""; fs::path dll = fs::u8path(lib); if (lib.empty()) { error = "the VR software's description is incomplete"; return false; }
    if (dll.is_relative() && dll.has_parent_path()) dll = (file.parent_path() / dll).lexically_normal();
    HMODULE m = dll.is_absolute() ? LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) : LoadLibraryW(dll.c_str());
    auto negotiate = m ? (PFN_xrNegotiateLoaderRuntimeInterface)GetProcAddress(m, r->Find("functions") && r->Find("functions")->Find("xrNegotiateLoaderRuntimeInterface") ? r->Find("functions")->Find("xrNegotiateLoaderRuntimeInterface")->str.c_str() : "xrNegotiateLoaderRuntimeInterface") : nullptr;
    if (!negotiate) { error = "the VR software could not be loaded: " + dll.u8string(); return false; }
    XrNegotiateLoaderInfo info{ XR_LOADER_INTERFACE_STRUCT_LOADER_INFO, XR_LOADER_INFO_STRUCT_VERSION, sizeof info, 1, XR_CURRENT_LOADER_RUNTIME_VERSION, XR_MAKE_VERSION(1, 0, 0), XR_MAKE_VERSION(1, 0x3ff, 0xfff) };
    XrNegotiateRuntimeRequest req{ XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST, XR_RUNTIME_INFO_STRUCT_VERSION, sizeof req };
    if (XR_FAILED(negotiate(&info, &req)) || !req.getInstanceProcAddr) { error = "the VR software uses a different version of OpenXR"; return false; }
    getProc = req.getInstanceProcAddr; return true;
}
#else
bool LoadRuntime(android_app* app, std::string& error) {
    void* lib = dlopen("libopenxr_loader.so", RTLD_NOW); getProc = lib ? (PFN_xrGetInstanceProcAddr)dlsym(lib, "xrGetInstanceProcAddr") : nullptr;
    if (!getProc) { error = "the OpenXR loader is missing"; return false; }
    PFN_xrInitializeLoaderKHR init = nullptr; getProc(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction*)&init);
    XrLoaderInitInfoAndroidKHR i{ XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR }; i.applicationVM = app->activity->vm; i.applicationContext = app->activity->clazz;
    return !init || Ok(init((XrLoaderInitInfoBaseHeaderKHR*)&i), "starting OpenXR", &error);
}
#endif

XrPath Path(const char* s) { XrPath p = XR_NULL_PATH; xrStringToPath(g.instance, s, &p); return p; }
XrAction MakeAction(const char* name, const char* title, XrActionType type) {
    XrActionCreateInfo i{ XR_TYPE_ACTION_CREATE_INFO }; strcpy(i.actionName, name); strcpy(i.localizedActionName, title); i.actionType = type; i.countSubactionPaths = 2; i.subactionPaths = g.hands; XrAction a = XR_NULL_HANDLE; Ok(xrCreateAction(g.set, &i, &a), title); return a;
}
void Suggest(const char* profile, std::initializer_list<std::pair<XrAction, const char*>> list) {     // "~" stands for each hand in turn
    std::vector<XrActionSuggestedBinding> b;
    for (auto& e : list) { std::string p = e.second; if (p[0] == '~') for (const char* h : { "/user/hand/left", "/user/hand/right" }) b.push_back({ e.first, Path((h + p.substr(1)).c_str()) }); else b.push_back({ e.first, Path(p.c_str()) }); }
    XrInteractionProfileSuggestedBinding s{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING }; s.interactionProfile = Path(profile); s.countSuggestedBindings = (uint32_t)b.size(); s.suggestedBindings = b.data();
    if (auto r = xrSuggestInteractionProfileBindings(g.instance, &s); XR_FAILED(r)) LOG_WARN("VR: controllers of the type %s are not available: %s", profile, Why(r).c_str());
}
bool MakeActions(std::string& error) {
    XrActionSetCreateInfo i{ XR_TYPE_ACTION_SET_CREATE_INFO }; strcpy(i.actionSetName, "game"); strcpy(i.localizedActionSetName, "Game"); if (!Ok(xrCreateActionSet(g.instance, &i, &g.set), "creating the controls", &error)) return false;
    g.hands[0] = Path("/user/hand/left"); g.hands[1] = Path("/user/hand/right");
    g.grip = MakeAction("grip_pose", "Hand", XR_ACTION_TYPE_POSE_INPUT); g.aim = MakeAction("aim_pose", "Pointing", XR_ACTION_TYPE_POSE_INPUT); g.trigger = MakeAction("trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT); g.squeeze = MakeAction("squeeze", "Grip", XR_ACTION_TYPE_FLOAT_INPUT);
    g.stick = MakeAction("stick", "Stick", XR_ACTION_TYPE_VECTOR2F_INPUT); g.primary = MakeAction("primary", "A or X", XR_ACTION_TYPE_BOOLEAN_INPUT); g.secondary = MakeAction("secondary", "B or Y", XR_ACTION_TYPE_BOOLEAN_INPUT); g.stickClick = MakeAction("stick_click", "Stick click", XR_ACTION_TYPE_BOOLEAN_INPUT);
    g.menu = MakeAction("menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT); g.buzz = MakeAction("vibration", "Vibration", XR_ACTION_TYPE_VIBRATION_OUTPUT);
    const std::pair<XrAction, const char*> grip{ g.grip, "~/input/grip/pose" }, aim{ g.aim, "~/input/aim/pose" }, buzz{ g.buzz, "~/output/haptic" }, stick{ g.stick, "~/input/thumbstick" }, click{ g.stickClick, "~/input/thumbstick/click" }, trigger{ g.trigger, "~/input/trigger/value" }, squeeze{ g.squeeze, "~/input/squeeze/value" };
    const std::pair<XrAction, const char*> x{ g.primary, "/user/hand/left/input/x/click" }, y{ g.secondary, "/user/hand/left/input/y/click" }, a{ g.primary, "/user/hand/right/input/a/click" }, b{ g.secondary, "/user/hand/right/input/b/click" }, menu{ g.menu, "/user/hand/left/input/menu/click" };
    Suggest("/interaction_profiles/khr/simple_controller", { grip, aim, buzz, { g.trigger, "~/input/select/click" }, menu });
    Suggest("/interaction_profiles/oculus/touch_controller", { grip, aim, buzz, stick, click, trigger, squeeze, x, y, a, b, menu });
    for (int h = 0; h < 2; h++) for (int k = 0; k < 2; k++) { XrActionSpaceCreateInfo s{ XR_TYPE_ACTION_SPACE_CREATE_INFO }; s.action = k ? g.aim : g.grip; s.subactionPath = g.hands[h]; s.poseInActionSpace.orientation.w = 1; if (!Ok(xrCreateActionSpace(g.session, &s, k ? &g.aimSpace[h] : &g.gripSpace[h]), "tracking the hands", &error)) return false; }
    XrSessionActionSetsAttachInfo at{ XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO }; at.countActionSets = 1; at.actionSets = &g.set; return Ok(xrAttachSessionActionSets(g.session, &at), "attaching the controls", &error);
}
bool MakeChain(Chain& c, int w, int h, int64_t format, std::string& error) {
    XrSwapchainCreateInfo i{ XR_TYPE_SWAPCHAIN_CREATE_INFO }; i.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT; i.format = format; i.sampleCount = i.faceCount = i.arraySize = i.mipCount = 1; i.width = w; i.height = h;
    if (!Ok(xrCreateSwapchain(g.session, &i, &c.handle), "creating images for the headset", &error)) return false;
    uint32_t n = 0; xrEnumerateSwapchainImages(c.handle, 0, &n, nullptr); c.images.resize(n); c.width = w; c.height = h;
    for (auto& m : c.images) m = { kChainImage };
    return Ok(xrEnumerateSwapchainImages(c.handle, n, &n, (XrSwapchainImageBaseHeader*)c.images.data()), "reading the headset's images", &error);
}
bool Copy(Chain& c, RenderTarget& t) {           // same bits: the picture is already gamma encoded, as the headset expects
    uint32_t index = 0; if (!Ok(xrAcquireSwapchainImage(c.handle, nullptr, &index), "getting an image")) return false;
    XrSwapchainImageWaitInfo w{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO }; w.timeout = XR_INFINITE_DURATION; bool ok = Ok(xrWaitSwapchainImage(c.handle, &w), "waiting for an image");
#if defined(ENGINE_VULKAN)
    if (ok && t.srv) Renderer::CopyBits(t, c.images[index].image, c.width, c.height); Vk::Submit();       // the headset may only be given finished recordings
#elif defined(_WIN32)
    if (ok && t.resolved) g.ctx->CopySubresourceRegion(c.images[index].texture, 0, 0, 0, 0, t.resolved.Get(), 0, nullptr);
#else
    if (ok && t.srv) Renderer::Copy(t.srv, c.images[index].image, c.width, c.height, &c != &g.hud);     // text is drawn the usual way up already
#endif
    xrReleaseSwapchainImage(c.handle, nullptr); return ok;
}

bool Create(const char* graphics, const char* platform, void* next, std::string& error) {
    PFN_xrCreateInstance create = nullptr; PFN_xrEnumerateInstanceExtensionProperties list = nullptr;
    getProc(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction*)&create); getProc(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction*)&list); if (!create || !list) { error = "the VR software does not answer"; return false; }
    uint32_t n = 0; list(nullptr, 0, &n, nullptr); std::vector<XrExtensionProperties> have(n, { XR_TYPE_EXTENSION_PROPERTIES }); list(nullptr, n, &n, have.data());
    auto has = [&](const char* e) { for (auto& p : have) if (!strcmp(p.extensionName, e)) return true; return false; };
    if (!has(graphics)) { error = std::string("the VR software does not support ") + graphics; return false; }
    std::vector<const char*> use{ graphics }; if (platform) use.push_back(platform); auto also = [&](const char* e) { if (!has(e)) return false; use.push_back(e); return true; };
    if ((g.hasHands = also(XR_EXT_HAND_TRACKING_EXTENSION_NAME))) { g.hasSource = also(XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME); g.hasGesture = also(XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME); }
    g.hasPassthrough = also(XR_FB_PASSTHROUGH_EXTENSION_NAME);
    if (has(XR_FB_SPATIAL_ENTITY_EXTENSION_NAME) && has(XR_FB_SPATIAL_ENTITY_QUERY_EXTENSION_NAME) && has(XR_FB_SPATIAL_ENTITY_STORAGE_EXTENSION_NAME) && has(XR_FB_SCENE_EXTENSION_NAME)) {
        for (const char* e : { XR_FB_SPATIAL_ENTITY_EXTENSION_NAME, XR_FB_SPATIAL_ENTITY_QUERY_EXTENSION_NAME, XR_FB_SPATIAL_ENTITY_STORAGE_EXTENSION_NAME, XR_FB_SCENE_EXTENSION_NAME }) also(e); g.hasRoom = true; also(XR_FB_SPATIAL_ENTITY_CONTAINER_EXTENSION_NAME);
        if (also(XR_FB_SCENE_CAPTURE_EXTENSION_NAME)) g.capture = 1;
    }
    XrInstanceCreateInfo i{ XR_TYPE_INSTANCE_CREATE_INFO, next }; strcpy(i.applicationInfo.applicationName, "4DSpace"); strcpy(i.applicationInfo.engineName, "4DSpace"); i.applicationInfo.applicationVersion = i.applicationInfo.engineVersion = 1; i.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34); i.enabledExtensionCount = (uint32_t)use.size(); i.enabledExtensionNames = use.data();
    if (!Ok(create(&i, &g.instance), "connecting to the VR software", &error)) return false;
#define X(n) if (XR_FAILED(getProc(g.instance, "xr" #n, (PFN_xrVoidFunction*)&xr##n)) || !xr##n) { error = "the VR software lacks xr" #n; return false; }
    XR_FUNCTIONS(X)
#undef X
#define X(n) getProc(g.instance, "xr" #n, (PFN_xrVoidFunction*)&xr##n) == XR_SUCCESS && xr##n &&
    g.hasHands = g.hasHands && XR_HAND_FUNCTIONS(X) true;
    g.hasPassthrough = g.hasPassthrough && XR_PASSTHROUGH_FUNCTIONS(X) true;
    g.hasRoom = g.hasRoom && XR_ROOM_FUNCTIONS(X) true;
    if (g.capture) getProc(g.instance, "xrRequestSceneCaptureFB", (PFN_xrVoidFunction*)&xrRequestSceneCaptureFB); else xrRequestSceneCaptureFB = nullptr; g.capture = 0;
#undef X
    XrSystemGetInfo s{ XR_TYPE_SYSTEM_GET_INFO }; s.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY; if (!Ok(xrGetSystem(g.instance, &s, &g.system), "finding a headset", &error)) return false;
    return true;
}
bool Begin(const void* binding, int64_t wanted, std::string& error) {
    XrSessionCreateInfo i{ XR_TYPE_SESSION_CREATE_INFO, binding }; i.systemId = g.system; if (!Ok(xrCreateSession(g.instance, &i, &g.session), "starting VR", &error)) return false;
    XrReferenceSpaceCreateInfo r{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO }; r.poseInReferenceSpace.orientation.w = 1; r.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL; if (!Ok(xrCreateReferenceSpace(g.session, &r, &g.local), "setting up the space", &error)) return false;
    r.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW; if (!Ok(xrCreateReferenceSpace(g.session, &r, &g.view), "setting up the space", &error)) return false;
    XrViewConfigurationView v[2] = { { XR_TYPE_VIEW_CONFIGURATION_VIEW }, { XR_TYPE_VIEW_CONFIGURATION_VIEW } }; uint32_t n = 0; if (!Ok(xrEnumerateViewConfigurationViews(g.instance, g.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, v), "reading the headset's size", &error)) return false; if (n != 2) { error = "only headsets with two views are supported"; return false; }
    XrEnvironmentBlendMode modes[8]; n = 0; if (XR_SUCCEEDED(xrEnumerateEnvironmentBlendModes(g.instance, g.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 8, &n, modes)) && n) { g.blend = modes[0]; for (uint32_t k = 0; k < n; k++) { if (modes[k] == XR_ENVIRONMENT_BLEND_MODE_OPAQUE) g.blend = modes[k]; g.canBlend |= modes[k] == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND; } }
    int64_t formats[64]; n = 0; if (!Ok(xrEnumerateSwapchainFormats(g.session, 64, &n, formats), "reading image formats", &error)) return false; if (std::find(formats, formats + n, wanted) == formats + n) { error = "the headset does not accept 8-bit sRGB images"; return false; }
    for (int e = 0; e < 2; e++) if (!MakeChain(g.eyes[e], v[e].recommendedImageRectWidth, v[e].recommendedImageRectHeight, wanted, error)) return false;
    return MakeChain(g.hud, VRSession::kHudWidth, VRSession::kHudHeight, wanted, error);
}
void Named() {
    XrSystemHandTrackingPropertiesEXT hands{ XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT }; XrSystemProperties p{ XR_TYPE_SYSTEM_PROPERTIES }; XrSystemPassthroughPropertiesFB see{ XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB }; if (g.hasHands) p.next = &hands; if (g.hasPassthrough) { see.next = p.next; p.next = &see; } XrInstanceProperties r{ XR_TYPE_INSTANCE_PROPERTIES }; xrGetSystemProperties(g.instance, g.system, &p); xrGetInstanceProperties(g.instance, &r);
    VR::Get().system = p.systemName; LOG_INFO("VR started: %s, %s, %d x %d per eye", p.systemName, r.runtimeName, g.eyes[0].width, g.eyes[0].height);
    g.hasPassthrough = g.hasPassthrough && see.supportsPassthrough; VR::Get().canPassthrough = g.hasPassthrough || g.canBlend;
    if (g.hasHands && hands.supportsHandTracking) for (int h = 0; h < 2; h++) {
        XrHandTrackingDataSourceEXT seen = XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT; XrHandTrackingDataSourceInfoEXT from{ XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT }; from.requestedDataSourceCount = 1; from.requestedDataSources = &seen;     // not guessed from a controller
        XrHandTrackerCreateInfoEXT i{ XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT, g.hasSource ? &from : nullptr }; i.hand = h ? XR_HAND_RIGHT_EXT : XR_HAND_LEFT_EXT; if (!Ok(xrCreateHandTrackerEXT(g.session, &i, &g.trackers[h]), "tracking bare hands")) g.trackers[h] = XR_NULL_HANDLE;
    }
}
void Clear() {
    // Destroying the instance also destroys everything made from it.
    if (g.session && xrDestroySession) xrDestroySession(g.session); if (g.instance && xrDestroyInstance) xrDestroyInstance(g.instance);
#if defined(ENGINE_VULKAN) || !defined(_WIN32)
    for (auto* t : { &g.targets[0], &g.targets[1], &g.hudTarget }) Renderer::Free(*t);
#endif
    g = {}; VR::Get() = {};
}
void Locate(XrSpace s, VR::Pose& p) {
    XrSpaceLocation l{ XR_TYPE_SPACE_LOCATION }; const auto need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    p.tracked = XR_SUCCEEDED(xrLocateSpace(s, g.local, g.time, &l)) && (l.locationFlags & need) == need; if (p.tracked) { p.pos = FromXr(l.pose.position); p.rot = FromXr(l.pose.orientation); }
}
// The joints of a hand that holds no controller.
bool ReadBareHand(int h) {
    auto& o = VR::Get().hands[h]; o.bare = false; if (!g.trackers[h]) return false;
    XrHandJointLocationEXT at[XR_HAND_JOINT_COUNT_EXT] = {}; XrHandTrackingAimStateFB gesture{ XR_TYPE_HAND_TRACKING_AIM_STATE_FB }; XrHandJointLocationsEXT l{ XR_TYPE_HAND_JOINT_LOCATIONS_EXT, g.hasGesture ? &gesture : nullptr }; l.jointCount = XR_HAND_JOINT_COUNT_EXT; l.jointLocations = at;
    XrHandJointsLocateInfoEXT i{ XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT }; i.baseSpace = g.local; i.time = g.time; if (XR_FAILED(xrLocateHandJointsEXT(g.trackers[h], &i, &l)) || !l.isActive) return false;
    if (!g.hasSource) {                        // some headsets also report hands that hold a controller
        XrInteractionProfileState p{ XR_TYPE_INTERACTION_PROFILE_STATE }; if (XR_SUCCEEDED(xrGetCurrentInteractionProfile(g.session, g.hands[h], &p)) && p.interactionProfile != XR_NULL_PATH && p.interactionProfile != Path("/interaction_profiles/khr/simple_controller")) return false;
    }
    const auto need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    for (int k = 0; k < VR::kJoints; k++) { auto& j = o.joints[k]; j.tracked = (at[k].locationFlags & need) == need; if (!j.tracked) return false; j.pos = FromXr(at[k].pose.position); j.rot = FromXr(at[k].pose.orientation); o.radius[k] = at[k].radius; }
    o.bare = true; if (VR::ReadGestures(h)) VR::Get().menu = true;
    // The headset's own gesture, with the palm towards the face, is not meant for the game.
    if (gesture.status & XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB) { o.finger = -1; o.trigger = o.x = o.y = 0; o.primary = o.secondary = false; } if (gesture.status & XR_HAND_TRACKING_AIM_MENU_PRESSED_BIT_FB) VR::Get().menu = true;
    return true;
}
// The cameras' view of the room, started when a scene first asks for it.
bool ShowRealRoom(bool on) {
    if (g.hasPassthrough && on && !g.layer) {
        XrPassthroughCreateInfoFB i{ XR_TYPE_PASSTHROUGH_CREATE_INFO_FB }; i.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; XrPassthroughLayerCreateInfoFB l{ XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB }; l.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; l.purpose = XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
        bool ok = Ok(xrCreatePassthroughFB(g.session, &i, &g.passthrough), "showing the real room"); if (ok) { l.passthrough = g.passthrough; ok = Ok(xrCreatePassthroughLayerFB(g.session, &l, &g.layer), "showing the real room"); }
        g.playing = ok; if (!ok) { g.hasPassthrough = false; g.layer = XR_NULL_HANDLE; VR::Get().canPassthrough = g.canBlend; }
    }
    if (g.layer && on != g.playing) { g.playing = on; if (on) xrPassthroughStartFB(g.passthrough); else xrPassthroughPauseFB(g.passthrough); }      // the cameras cost power
    return on && (g.layer || g.canBlend);
}

// ---------------------------------------------------------------- the scan of the room

bool RoomAllowed() {                           // on the headset itself the player has to agree
#ifndef _WIN32
    if (g.allowed || g.frame % 60) return g.allowed;
    JavaVM* vm = g.app->activity->vm; JNIEnv* env = nullptr; if (vm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK && vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
    jobject activity = g.app->activity->clazz; jclass c = env->GetObjectClass(activity); jstring name = env->NewStringUTF("com.oculus.permission.USE_SCENE");
    g.allowed = env->CallIntMethod(activity, env->GetMethodID(c, "checkSelfPermission", "(Ljava/lang/String;)I"), name) == 0;
    if (!g.allowed && !g.requested) { g.requested = true; jclass text = env->FindClass("java/lang/String"); jobjectArray list = env->NewObjectArray(1, text, name); env->CallVoidMethod(activity, env->GetMethodID(c, "requestPermissions", "([Ljava/lang/String;I)V"), list, 1); env->DeleteLocalRef(list); env->DeleteLocalRef(text); }
    if (env->ExceptionCheck()) env->ExceptionClear(); env->DeleteLocalRef(name); env->DeleteLocalRef(c); return g.allowed;
#else
    return true;
#endif
}
bool HasPart(XrSpace s, XrSpaceComponentTypeFB type) { XrSpaceComponentStatusFB is{ XR_TYPE_SPACE_COMPONENT_STATUS_FB }; return XR_SUCCEEDED(xrGetSpaceComponentStatusFB(s, type, &is)) && is.enabled; }
void ForgetRoom() { for (auto& t : g.things) xrDestroySpace(t.space); g.things.clear(); if (!VR::Get().room.empty()) VR::Get().roomVersion++; VR::Get().room.clear(); }
void TakeRoom(XrAsyncRequestIdFB id) {
    XrSpaceQueryResultsFB r{ XR_TYPE_SPACE_QUERY_RESULTS_FB }; if (!Ok(xrRetrieveSpaceQueryResultsFB(g.session, id, &r), "reading the scan of the room") || !r.resultCountOutput) return;
    std::vector<XrSpaceQueryResultFB> list(r.resultCountOutput); r.resultCapacityInput = (uint32_t)list.size(); r.results = list.data(); if (!Ok(xrRetrieveSpaceQueryResultsFB(g.session, id, &r), "reading the scan of the room")) return; list.resize(std::min<size_t>(list.size(), r.resultCountOutput));
    for (auto& q : list) {
        RoomThing t{ q.space }; char text[512] = ""; XrSemanticLabelsSupportInfoFB know{ XR_TYPE_SEMANTIC_LABELS_SUPPORT_INFO_FB }; know.flags = XR_SEMANTIC_LABELS_SUPPORT_MULTIPLE_SEMANTIC_LABELS_BIT_FB | XR_SEMANTIC_LABELS_SUPPORT_ACCEPT_DESK_TO_TABLE_MIGRATION_BIT_FB;
        know.recognizedLabels = "TABLE,COUCH,FLOOR,CEILING,WALL_FACE,WINDOW_FRAME,DOOR_FRAME,STORAGE,BED,SCREEN,LAMP,PLANT,WALL_ART,OTHER"; XrSemanticLabelsFB l{ XR_TYPE_SEMANTIC_LABELS_FB, &know }; l.bufferCapacityInput = sizeof text - 1; l.buffer = text;
        if (XR_SUCCEEDED(xrGetSpaceSemanticLabelsFB(g.session, q.space, &l))) { t.label.assign(text, std::min<size_t>(l.bufferCountOutput, sizeof text - 1)); t.label = t.label.substr(0, t.label.find_first_of(std::string(",\0", 2))); }
        XrRect3DfFB box{}; XrRect2Df flat{}; bool ok = false;     // z turns around, as for all positions
        if (HasPart(q.space, XR_SPACE_COMPONENT_TYPE_BOUNDED_3D_FB) && XR_SUCCEEDED(xrGetSpaceBoundingBox3DFB(g.session, q.space, &box))) { t.size = { box.extent.width, box.extent.height, box.extent.depth, 0 }; t.middle = { box.offset.x + t.size.x / 2, box.offset.y + t.size.y / 2, -(box.offset.z + t.size.z / 2), 0 }; ok = true; }
        else if (HasPart(q.space, XR_SPACE_COMPONENT_TYPE_BOUNDED_2D_FB) && XR_SUCCEEDED(xrGetSpaceBoundingBox2DFB(g.session, q.space, &flat))) { t.size = { flat.extent.width, flat.extent.height, 0, 0 }; t.middle = { flat.offset.x + t.size.x / 2, flat.offset.y + t.size.y / 2, 0, 0 }; ok = true; }
        if (!ok || t.label.empty()) { xrDestroySpace(q.space); continue; }
        if (!HasPart(q.space, XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB)) { XrSpaceComponentStatusSetInfoFB on{ XR_TYPE_SPACE_COMPONENT_STATUS_SET_INFO_FB }; on.componentType = XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB; on.enabled = XR_TRUE; XrAsyncRequestIdFB request; xrSetSpaceComponentStatusFB(q.space, &on, &request); }
        g.things.push_back(t);
    }
}
void UpdateRoom() {
    auto& v = VR::Get(); g.frame++; if (!v.wantRoom || !v.focused) return;
    if (!g.hasRoom) { v.roomState = VR::RoomUnsupported; return; } if (!RoomAllowed()) { v.roomState = VR::RoomDenied; return; }
    if (v.scanRoom && !g.capture) { v.scanRoom = false; XrSceneCaptureRequestInfoFB i{ XR_TYPE_SCENE_CAPTURE_REQUEST_INFO_FB }; if (!xrRequestSceneCaptureFB || !Ok(xrRequestSceneCaptureFB(g.session, &i, &g.capture), "scanning the room")) g.capture = 0; }
    if (!g.asked) {
        g.asked = true; XrSpaceStorageLocationFilterInfoFB where{ XR_TYPE_SPACE_STORAGE_LOCATION_FILTER_INFO_FB }; where.location = XR_SPACE_STORAGE_LOCATION_LOCAL_FB; XrSpaceComponentFilterInfoFB what{ XR_TYPE_SPACE_COMPONENT_FILTER_INFO_FB, &where }; what.componentType = XR_SPACE_COMPONENT_TYPE_SEMANTIC_LABELS_FB;
        XrSpaceQueryInfoFB i{ XR_TYPE_SPACE_QUERY_INFO_FB }; i.queryAction = XR_SPACE_QUERY_ACTION_LOAD_FB; i.maxResultCount = 100; i.filter = (const XrSpaceFilterInfoBaseHeaderFB*)&what; v.roomState = VR::RoomSearching;
        if (!Ok(xrQuerySpacesFB(g.session, (const XrSpaceQueryInfoBaseHeaderFB*)&i, &g.query), "asking for the scan of the room")) v.roomState = VR::RoomEmpty;
    }
    // Places are given relative to where the player started, which changes when the view is reset.
    if (g.things.empty() || (g.frame % 30 && v.room.size() == g.things.size())) return;
    std::vector<VR::RoomPart> now; for (auto& t : g.things) { VR::RoomPart p; Locate(t.space, p.pose); if (!p.pose.tracked) continue; p.label = t.label; p.size = t.size; p.pose.pos += p.pose.rot * t.middle; now.push_back(p); }
    if (now.size() != v.room.size()) v.roomVersion++; v.room = std::move(now);
}
void ReadControls() {
    auto& v = VR::Get(); XrActiveActionSet a{ g.set, XR_NULL_PATH }; XrActionsSyncInfo sync{ XR_TYPE_ACTIONS_SYNC_INFO }; sync.countActiveActionSets = 1; sync.activeActionSets = &a; bool on = xrSyncActions(g.session, &sync) == XR_SUCCESS; v.menu = false;
    for (int h = 0; h < 2; h++) {
        VR::Hand& o = v.hands[h]; o.trigger = o.squeeze = o.x = o.y = 0; o.primary = o.secondary = o.stick = false; if (!on) { if (!ReadBareHand(h)) { Locate(g.gripSpace[h], o.grip); Locate(g.aimSpace[h], o.aim); } continue; } if (ReadBareHand(h)) { v.buzz[h] = 0; continue; } if (o.finger >= 0) { o.finger = -1; o.inReach = false; } Locate(g.gripSpace[h], o.grip); Locate(g.aimSpace[h], o.aim);
        XrActionStateGetInfo i{ XR_TYPE_ACTION_STATE_GET_INFO }; i.subactionPath = g.hands[h];
        auto number = [&](XrAction x) { i.action = x; XrActionStateFloat s{ XR_TYPE_ACTION_STATE_FLOAT }; return XR_SUCCEEDED(xrGetActionStateFloat(g.session, &i, &s)) && s.isActive ? s.currentState : 0.0f; };
        auto button = [&](XrAction x) { i.action = x; XrActionStateBoolean s{ XR_TYPE_ACTION_STATE_BOOLEAN }; return XR_SUCCEEDED(xrGetActionStateBoolean(g.session, &i, &s)) && s.isActive && s.currentState; };
        o.trigger = number(g.trigger); o.squeeze = number(g.squeeze); o.primary = button(g.primary); o.secondary = button(g.secondary); o.stick = button(g.stickClick); v.menu |= button(g.menu);
        i.action = g.stick; XrActionStateVector2f s{ XR_TYPE_ACTION_STATE_VECTOR2F }; if (XR_SUCCEEDED(xrGetActionStateVector2f(g.session, &i, &s)) && s.isActive) { o.x = s.currentState.x; o.y = s.currentState.y; }
        if (v.buzz[h] > 0) { XrHapticVibration b{ XR_TYPE_HAPTIC_VIBRATION }; b.amplitude = v.buzz[h]; b.duration = (XrDuration)(v.buzzSeconds[h] * 1e9); b.frequency = XR_FREQUENCY_UNSPECIFIED; XrHapticActionInfo t{ XR_TYPE_HAPTIC_ACTION_INFO }; t.action = g.buzz; t.subactionPath = g.hands[h]; xrApplyHapticFeedback(g.session, &t, (XrHapticBaseHeader*)&b); v.buzz[h] = 0; }
    }
}
void Poll() {
    for (;;) {
        XrEventDataBuffer e{ XR_TYPE_EVENT_DATA_BUFFER }; if (xrPollEvent(g.instance, &e) != XR_SUCCESS) return;
        if (e.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) g.lost = true;
        if (e.type == XR_TYPE_EVENT_DATA_SPACE_QUERY_RESULTS_AVAILABLE_FB && ((XrEventDataSpaceQueryResultsAvailableFB&)e).requestId == g.query) TakeRoom(g.query);
        if (e.type == XR_TYPE_EVENT_DATA_SPACE_QUERY_COMPLETE_FB && ((XrEventDataSpaceQueryCompleteFB&)e).requestId == g.query) { VR::Get().roomState = g.things.empty() ? VR::RoomEmpty : VR::RoomReady; LOG_INFO("VR: the scan of the room has %d parts", (int)g.things.size()); }
        if (e.type == XR_TYPE_EVENT_DATA_SCENE_CAPTURE_COMPLETE_FB) { g.capture = 0; ForgetRoom(); g.asked = false; }
        if (e.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        g.state = ((XrEventDataSessionStateChanged&)e).state; VR::Get().focused = g.state == XR_SESSION_STATE_FOCUSED;
        if (g.state == XR_SESSION_STATE_READY) { XrSessionBeginInfo b{ XR_TYPE_SESSION_BEGIN_INFO }; b.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO; g.running = Ok(xrBeginSession(g.session, &b), "showing the game in the headset"); }
        else if (g.state == XR_SESSION_STATE_STOPPING) { xrEndSession(g.session); g.running = false; }
        else if (g.state == XR_SESSION_STATE_EXITING || g.state == XR_SESSION_STATE_LOSS_PENDING) g.lost = true;
    }
}
}

#if defined(ENGINE_VULKAN)
bool VRSession::Start(void* androidApp, bool simulated, std::string& error) {
    Stop(); g.simulated = simulated; void* next = nullptr; const char* platform = nullptr;
#ifdef _WIN32
    (void)androidApp; bool ok = LoadRuntime(simulated, error);
#else
    auto* app = g.app = (android_app*)androidApp; XrInstanceCreateInfoAndroidKHR android{ XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR }; android.applicationVM = app->activity->vm; android.applicationActivity = app->activity->clazz; next = &android; platform = XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME; bool ok = LoadRuntime(app, error);
#endif
    ok = ok && Create(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME, platform, next, error); XrGraphicsBindingVulkan2KHR b{ XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR };
    if (ok) {
        PFN_xrGetVulkanGraphicsRequirements2KHR need = nullptr; PFN_xrCreateVulkanInstanceKHR makeInstance = nullptr; PFN_xrGetVulkanGraphicsDevice2KHR pick = nullptr; PFN_xrCreateVulkanDeviceKHR makeDevice = nullptr;
        getProc(g.instance, "xrGetVulkanGraphicsRequirements2KHR", (PFN_xrVoidFunction*)&need); getProc(g.instance, "xrCreateVulkanInstanceKHR", (PFN_xrVoidFunction*)&makeInstance); getProc(g.instance, "xrGetVulkanGraphicsDevice2KHR", (PFN_xrVoidFunction*)&pick); getProc(g.instance, "xrCreateVulkanDeviceKHR", (PFN_xrVoidFunction*)&makeDevice);
        XrGraphicsRequirementsVulkan2KHR r{ XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR }; if (!need || !makeInstance || !pick || !makeDevice) { ok = false; error = "the VR software's support for Vulkan is incomplete"; } ok = ok && Ok(need(g.instance, g.system, &r), "checking the graphics card", &error);
        auto choose = [&](VkInstance i) { XrVulkanGraphicsDeviceGetInfoKHR d{ XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR }; d.systemId = g.system; d.vulkanInstance = i; VkPhysicalDevice p = nullptr; Ok(pick(g.instance, &d, &p), "finding the headset's graphics card"); return p; };
        if (ok && !Vk::Ready()) {
            Vk::Hooks h; h.pick = choose;
            h.instance = [&](PFN_vkGetInstanceProcAddr proc, const VkInstanceCreateInfo& i, VkInstance& out) { XrVulkanInstanceCreateInfoKHR c{ XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR }; c.systemId = g.system; c.pfnGetInstanceProcAddr = proc; c.vulkanCreateInfo = &i; VkResult v = VK_ERROR_INITIALIZATION_FAILED; return Ok(makeInstance(g.instance, &c, &out, &v), "starting Vulkan") ? v : VK_ERROR_INITIALIZATION_FAILED; };
            h.device = [&](PFN_vkGetInstanceProcAddr proc, VkPhysicalDevice p, const VkDeviceCreateInfo& i, VkDevice& out) { XrVulkanDeviceCreateInfoKHR c{ XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR }; c.systemId = g.system; c.pfnGetInstanceProcAddr = proc; c.vulkanPhysicalDevice = p; c.vulkanCreateInfo = &i; VkResult v = VK_ERROR_INITIALIZATION_FAILED; return Ok(makeDevice(g.instance, &c, &out, &v), "starting Vulkan") ? v : VK_ERROR_INITIALIZATION_FAILED; };
            ok = Vk::Start(true, &h, error);
        } else if (ok && choose(Vk::Get().instance) != Vk::Get().gpu) { ok = false; error = "the headset is connected to another graphics card than the one this program uses"; }
        b.instance = Vk::Get().instance; b.physicalDevice = Vk::Get().gpu; b.device = Vk::Get().device; b.queueFamilyIndex = Vk::Get().family;
    }
    ok = ok && Begin(&b, VK_FORMAT_R8G8B8A8_SRGB, error);
#elif defined(_WIN32)
bool VRSession::Start(ID3D11Device* dev, ID3D11DeviceContext* ctx, bool simulated, std::string& error) {
    Stop(); g.dev = dev; g.ctx = ctx; g.simulated = simulated; bool ok = LoadRuntime(simulated, error) && Create(XR_KHR_D3D11_ENABLE_EXTENSION_NAME, nullptr, nullptr, error);
    if (ok) {
        PFN_xrGetD3D11GraphicsRequirementsKHR need = nullptr; getProc(g.instance, "xrGetD3D11GraphicsRequirementsKHR", (PFN_xrVoidFunction*)&need); XrGraphicsRequirementsD3D11KHR r{ XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR };
        ok = need && Ok(need(g.instance, g.system, &r), "checking the graphics card", &error);
        ComPtr<IDXGIDevice> d; ComPtr<IDXGIAdapter> a; DXGI_ADAPTER_DESC desc{}; if (ok && SUCCEEDED(g.dev.As(&d)) && SUCCEEDED(d->GetAdapter(&a))) a->GetDesc(&desc);
        if (ok && !simulated && memcmp(&desc.AdapterLuid, &r.adapterLuid, sizeof(LUID))) { ok = false; error = "the headset is connected to another graphics card than the one this program uses. Choose the same one in Windows' graphics settings."; }
    }
    XrGraphicsBindingD3D11KHR b{ XR_TYPE_GRAPHICS_BINDING_D3D11_KHR }; b.device = dev;
    ok = ok && Begin(&b, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, error);
#else
bool VRSession::Start(void* androidApp, void* display, void* config, void* context, std::string& error) {
    Stop(); auto* app = g.app = (android_app*)androidApp; XrInstanceCreateInfoAndroidKHR next{ XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR }; next.applicationVM = app->activity->vm; next.applicationActivity = app->activity->clazz;
    bool ok = LoadRuntime(app, error) && Create(XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME, XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, &next, error);
    if (ok) { PFN_xrGetOpenGLESGraphicsRequirementsKHR need = nullptr; getProc(g.instance, "xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&need); XrGraphicsRequirementsOpenGLESKHR r{ XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR }; ok = need && Ok(need(g.instance, g.system, &r), "checking the graphics", &error); }
    XrGraphicsBindingOpenGLESAndroidKHR b{ XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR }; b.display = (EGLDisplay)display; b.config = (EGLConfig)config; b.context = (EGLContext)context;
    ok = ok && Begin(&b, GL_SRGB8_ALPHA8, error);
#endif
    ok = ok && MakeActions(error); if (!ok) { Clear(); return false; }
    VR::Get().active = true; Named(); return true;
}
void VRSession::Stop() { if (g.instance) { if (g.inFrame) EndFrame(nullptr); LOG_INFO("VR stopped"); } Clear(); }

void VRSession::BeginFrame() {
    if (!g.session) return;
    if (g.inFrame) EndFrame(nullptr);             // nothing was drawn since the last time
    Poll(); if (g.lost) { LOG_WARN("VR was ended by the headset"); Stop(); return; }
    if (!g.running) { VR::Get().focused = false; return; }
    XrFrameState f{ XR_TYPE_FRAME_STATE }; XrFrameWaitInfo w{ XR_TYPE_FRAME_WAIT_INFO }; XrFrameBeginInfo b{ XR_TYPE_FRAME_BEGIN_INFO };
    if (!Ok(xrWaitFrame(g.session, &w, &f), "waiting for the headset") || !Ok(xrBeginFrame(g.session, &b), "starting a frame")) { g.lost = true; return; }
    g.inFrame = true; g.time = f.predictedDisplayTime; g.visible = f.shouldRender; g.rendered = false;
    auto& v = VR::Get(); Locate(g.view, v.head);
    XrViewLocateInfo l{ XR_TYPE_VIEW_LOCATE_INFO }; l.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO; l.displayTime = g.time; l.space = g.local; XrViewState s{ XR_TYPE_VIEW_STATE }; uint32_t n = 0; const auto need = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    if (XR_FAILED(xrLocateViews(g.session, &l, &s, 2, &n, g.views)) || (s.viewStateFlags & need) != need) g.visible = false;
    else for (int e = 0; e < 2; e++) { auto& x = g.views[e]; auto& o = v.eyes[e]; o.pos = FromXr(x.pose.position); o.rot = FromXr(x.pose.orientation); o.left = std::tan(x.fov.angleLeft); o.right = std::tan(x.fov.angleRight); o.up = std::tan(x.fov.angleUp); o.down = std::tan(x.fov.angleDown); }
    ReadControls(); UpdateRoom();
}
void VRSession::Render(Renderer& r, const Scene& scene) {
    VR::Rig rig = VR::RigOf(scene); auto* c = FindGameCamera(scene); if (!g.inFrame || !g.visible || !rig.valid) return;
    RenderOptions o; o.ghostOpacity = c->ghostOpacity; o.ghostRange = c->ghostRange; o.time = scene.time; g.rendered = true; Camera4 middle = c->View(); middle.pos = rig.pos + rig.basis * VR::Get().head.pos; middle.basis = rig.basis * VR::Get().head.rot; o.shadowCamera = &middle;
    g.real = VR::Get().passthrough = ShowRealRoom(scene.env.passthrough); if (g.real) { o.sky = false; o.background = {}; }      // nothing drawn: see-through
    for (int e = 0; e < 2; e++) {
        auto& x = VR::Get().eyes[e]; Camera4 cam = c->View(); cam.pos = rig.pos + rig.basis * x.pos; cam.basis = rig.basis * x.rot; cam.tanX = (x.right - x.left) / 2; cam.tanY = (x.up - x.down) / 2; cam.shiftX = (x.right + x.left) / 2; cam.shiftY = (x.up + x.down) / 2; o.keepShadows = e > 0;
        r.Resize(g.targets[e], g.eyes[e].width, g.eyes[e].height); r.Render(g.targets[e], cam, scene, o); g.rendered &= Copy(g.eyes[e], g.targets[e]);
        g.shown[e] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW }; g.shown[e].pose = g.views[e].pose; g.shown[e].fov = g.views[e].fov; g.shown[e].subImage.swapchain = g.eyes[e].handle; g.shown[e].subImage.imageRect.extent = { g.eyes[e].width, g.eyes[e].height };
    }
}
const RenderTarget* VRSession::Mirror(int eye) { return g.session && g.targets[eye].srv ? &g.targets[eye] : nullptr; }
const RenderTarget* VRSession::Hud() { return g.session && g.hudTarget.srv && g.hudShown ? &g.hudTarget : nullptr; }
bool VRSession::InFrame() { return g.inFrame; }
bool VRSession::IsSimulated() { return g.simulated; }
void VRSession::EndFrame(const std::function<void(RenderTarget&)>& drawHud) {
    if (!g.inFrame) return;
    g.inFrame = false; std::vector<XrCompositionLayerBaseHeader*> layers;
    XrCompositionLayerProjection p{ XR_TYPE_COMPOSITION_LAYER_PROJECTION }; p.space = g.local; p.viewCount = 2; p.views = g.shown; XrCompositionLayerPassthroughFB room{ XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB };
    if (g.rendered && g.real) { p.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT; if (g.layer) { room.flags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT; room.layerHandle = g.layer; layers.push_back((XrCompositionLayerBaseHeader*)&room); } }
    if (g.rendered) layers.push_back((XrCompositionLayerBaseHeader*)&p);
    XrCompositionLayerQuad q{ XR_TYPE_COMPOSITION_LAYER_QUAD };
    g.hudShown = g.rendered && drawHud;
    if (g.rendered && drawHud) {
        if (!g.hudTarget.srv) MakeFlatTarget(g.hudTarget, kHudWidth, kHudHeight);
        drawHud(g.hudTarget); q.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT; q.space = g.local; q.eyeVisibility = XR_EYE_VISIBILITY_BOTH; q.pose.orientation = { -0.13f, 0, 0, 0.9915f }; q.pose.position = { 0, -0.278f, -1.772f };      // tilted, with the lower half a little below the eyes
        q.size = { 1.5f, 1.5f * kHudHeight / kHudWidth };
        q.subImage.swapchain = g.hud.handle; q.subImage.imageRect.extent = { kHudWidth, kHudHeight }; if (Copy(g.hud, g.hudTarget)) layers.push_back((XrCompositionLayerBaseHeader*)&q);
    }
    XrFrameEndInfo e{ XR_TYPE_FRAME_END_INFO }; e.displayTime = g.time; e.environmentBlendMode = g.rendered && g.real && !g.layer ? XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND : g.blend; e.layerCount = (uint32_t)layers.size(); e.layers = layers.data(); if (!Ok(xrEndFrame(g.session, &e), "showing the image")) g.lost = true;
}
void VRSession::SimulateScript(const std::string& steps) {      // "10:rx 1;30:rx 0": at frame 10 push the right stick
    for (size_t i = 0; i < steps.size();) { size_t e = std::min(steps.find(';', i), steps.size()); int f = 0; char name[24] = ""; float v = 0; if (sscanf(steps.substr(i, e - i).c_str(), "%d:%23s %f", &f, name, &v) == 3) script.push_back({ f, { name, v } }); i = e + 1; }
}
void VRSession::SimulateFrame(int frame) {
#ifdef _WIN32       // only PCs have the simulated headset
    for (auto& s : script) if (s.first == frame) SimulatedInput(s.second.first, s.second.second);
#endif
}
