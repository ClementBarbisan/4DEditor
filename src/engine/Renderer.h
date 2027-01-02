// Direct3D 11 renderer. Tetrahedra go to the GPU untouched; a geometry shader intersects each one
// with the camera's 3D hyperplane and emits the resulting triangle or quad.
#pragma once
#include "RenderData.h"
#if defined(ENGINE_VULKAN)
#include "RendererVK.h"
#elif !defined(_WIN32)
#include "RendererGL.h"
#else
#include <d3d11.h>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

struct RenderTarget {
    int width = 0, height = 0;
    ComPtr<ID3D11Texture2D> color, depth, resolved;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11ShaderResourceView> srv;      // the finished image; may change with every Render
    ComPtr<ID3D11ShaderResourceView> depthSrv, stencilSrv;
    ComPtr<ID3D11RenderTargetView> resolvedRtv, spareRtv; ComPtr<ID3D11Texture2D> spare; ComPtr<ID3D11ShaderResourceView> spareSrv;   // for fullscreen shaders
};

struct TextureView { ID3D11ShaderResourceView *color = nullptr, *raw = nullptr; int width = 0, height = 0; };   // raw: without gamma decoding

class Renderer {
public:
    bool Init(ID3D11Device* device, ID3D11DeviceContext* context);
    void Resize(RenderTarget& t, int w, int h); static void Free(RenderTarget& t) { t = {}; }
    void Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& opt);
    void Render(RenderTarget& t, const Camera4& cam, const std::vector<DrawItem>& items, const std::vector<const Light*>& lights,
                const Environment& env, const RenderOptions& opt);
    static std::vector<DrawItem> Collect(const Scene& scene, const Camera4* viewer = nullptr) { return RenderData::Collect(scene, viewer); }
    RenderStats stats;
    ID3D11Device* Device() const { return dev; } ID3D11DeviceContext* Context() const { return ctx; }
    std::map<std::string, TextureView> pictures;     // of the interface in the scene, with names that start with @
    TextureView Texture(const std::string& name);   // a file in <assets>/textures; empty if it cannot be loaded
    static bool CheckShader(const std::string& name, const ShaderInfo& info, std::string& error, int& line);   // compiles without using it
    // Every shader a game needs, as GLSL for the Quest and for browsers: { "vs": {...}, "ps": {...} }.
    static bool Portable(const std::vector<std::string>& names, Json& out, std::string& error, bool vulkan = false);
    void ForgetTextures() { textures.clear(); }     // only between two frames
    bool RefreshTextures();                         // reloads files that changed on disk; true if there were any

private:
    struct GpuMesh { ComPtr<ID3D11Buffer> vb, ib, edges; UINT indexCount = 0, edgeVerts = 0; uint64_t version = 0; const Mesh4D* rest = nullptr; int used = 0; ComPtr<ID3D11UnorderedAccessView> vbOut, edgesOut; uint64_t edgesVersion = 0; };    // vbOut: a shader fills it. version, used: for shapes that move
    struct Shader { ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11GeometryShader> gs; ComPtr<ID3D11PixelShader> ps; };
    GpuMesh& Upload(const Mesh4D& m, bool edges = false); static GpuMesh Load(ID3D11Device* dev, const Mesh4D& m, bool still, bool filled = false);
    static bool Compile(const char* entry, const char* target, ComPtr<ID3DBlob>& out, const D3D_SHADER_MACRO* macros = nullptr);
    static bool CompileCustom(const ShaderInfo& s, const std::string& name, bool clipped, bool sprite, bool quick, ComPtr<ID3DBlob>& out, std::string& error, int& line, bool portable = false);
    ID3D11PixelShader* Custom(const std::string& name, bool fullscreen, bool clipped, bool sprite = false);   // nullptr if it does not work
    void BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear);
    const Surface& Visible(const DrawItem& it);     // its look, or bright pink when a file it needs is missing
    ID3D11DepthStencilState* DepthState(const Surface& s);
    void DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m);
    void ApplyEffects(RenderTarget& t, const RenderOptions& opt);
    void Bind(const Shader& s, ID3D11InputLayout* layout, D3D11_PRIMITIVE_TOPOLOGY topology);
    void SetObject(const DrawItem& it, const Camera4& cam, const float wire[4], const Vec4& wireColor);
    struct GpuTexture { ComPtr<ID3D11ShaderResourceView> color, raw; int width = 0, height = 0; long long time = 0; };
    void LoadTexture(const std::string& name, GpuTexture& t);
    // Cuts that are kept, so that what is drawn several times, in the shadows or in the next pictures, is cut only once.
    struct KeptCut { const Mesh4D* mesh = nullptr; uint64_t version = 0; RenderData::Plane plane; ComPtr<ID3D11Buffer> vb; size_t room = 0, corners = 0; const RenderTarget* view = nullptr; int used = 0; bool taken = false; };
    std::vector<std::unique_ptr<KeptCut>> kept; std::map<const Mesh4D*, RenderData::CutSizes> cutSizes; std::vector<KeptCut*> cutOf; ComPtr<ID3D11VertexShader> keepVs, flatVs, flatShadowVs; ComPtr<ID3D11GeometryShader> keepGs; void KeepCuts(const RenderTarget& t, const std::vector<DrawItem>& items, const Camera4& cam);
    // What is known about objects that may be behind others. The answers come a few pictures later. `hidden` only decides how an object is drawn: one that was hidden
    // is drawn last, and only if the graphics card finds, in the same picture, that its box can be seen. So nothing ever appears too late.
    struct Behind { ComPtr<ID3D11Predicate> ask[4]; bool open[4] = {}; int next = 0, used = 0, seen = 0; bool hidden = false; };      // seen: how many answers in a row said that it is visible
    std::map<std::tuple<const RenderTarget*, uint64_t, int>, Behind> behind; ComPtr<ID3D11VertexShader> boxVs; ComPtr<ID3D11Buffer> boxCB; unsigned picture = 0;
    // Models that move: a compute shader brings the vertices to where the bones are.
    struct BendData { ComPtr<ID3D11ShaderResourceView> corners, from, fromEdges, stations, uvs; UINT verts = 0, edges = 0; }; ComPtr<ID3D11ComputeShader> bendCs; ComPtr<ID3D11Buffer> bendCB, bendJoints, bendCenters; ComPtr<ID3D11ShaderResourceView> bendJointsSrv, bendCentersSrv; size_t bendRoom = 0, centerRoom = 0;
    bool Bend(const Mesh4D& m, GpuMesh& g, bool edges); ComPtr<ID3D11ShaderResourceView> List(const void* data, size_t count, UINT stride, ComPtr<ID3D11Buffer>* keep = nullptr);
    ID3D11Predicate* Ask(Behind& b, const RenderData::SliceBox& box);
    template <class T> void Update(ID3D11Buffer* b, const T& data);

    ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    std::map<const Mesh4D*, GpuMesh> meshes; std::map<std::string, GpuTexture> textures;
    Shader slice, shadow, wire, sky, grid; ComPtr<ID3D11PixelShader> sliceClipped, sprite, spriteClipped; ComPtr<ID3D11VertexShader> spriteVs;
    ComPtr<ID3D11Buffer> spriteBuffer; ComPtr<ID3D11ShaderResourceView> spriteSrv; UINT spriteCapacity = 0;
    struct CustomEntry { ComPtr<ID3D11PixelShader> ps; int version = 0; }; std::map<std::string, CustomEntry> customs;
    std::map<int, ComPtr<ID3D11DepthStencilState>> depthStates; ComPtr<ID3D11ShaderResourceView> white;
    ComPtr<ID3D11InputLayout> meshLayout, edgeLayout;
    ComPtr<ID3D11Buffer> frameCB, objectCB, propertyCB;
    ComPtr<ID3D11RasterizerState> raster, rasterShadow;
    ComPtr<ID3D11DepthStencilState> depthOn, depthRead, depthOff;
    ComPtr<ID3D11BlendState> blendAlpha, blendAdd, blendNothing;
    ComPtr<ID3D11SamplerState> shadowSampler, smooth, pixelated, clampSampler;
    ComPtr<ID3D11DepthStencilView> shadowDsv; ComPtr<ID3D11ShaderResourceView> shadowSrv;
};
#endif
