#include "Renderer.h"
#include "Model.h"
#include "Assets.h"
#include "Glsl.h"
#include "Image.h"
#include "Log.h"
#include "Shaders.h"
#include <cstring>
#include <d3dcompiler.h>
#include <filesystem>
#include <unordered_map>

using RenderData::Clipped;
using RenderData::kShadowSize;
namespace {
constexpr UINT kSamples = 4;

}

template <class T> void Renderer::Update(ID3D11Buffer* b, const T& data) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { memcpy(m.pData, &data, sizeof(T)); ctx->Unmap(b, 0); }
}

bool Renderer::Compile(const char* entry, const char* target, ComPtr<ID3DBlob>& out, const D3D_SHADER_MACRO* macros) {
    ComPtr<ID3DBlob> err; static const std::string source = std::string(kShaderCommon) + kShaderMain;
    HRESULT hr = D3DCompile(source.data(), source.size(), "4DSpace.hlsl", macros, nullptr, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err);
    if (FAILED(hr)) LOG_ERROR("Shader %s: %s", entry, err ? (const char*)err->GetBufferPointer() : "compile failed");
    return SUCCEEDED(hr);
}

// Puts a project shader between the two parts of the built-in source, with its properties as a constant buffer.
bool Renderer::CompileCustom(const ShaderInfo& s, const std::string& name, bool clipped, bool sprite, bool quick, ComPtr<ID3DBlob>& out, std::string& error, int& line, bool portable) {
    if (!s.ok) { error = s.error; line = s.line; return false; }
    std::string file = name + ".hlsl", source = kShaderCommon, buffer; int slot = 0, texture = 0;
    for (auto& p : s.properties) {
        if (p.type == ScriptProperty::Texture) { source += "Texture2D " + p.name + " : register(t" + std::to_string(6 + texture++) + ");\n"; continue; }
        buffer += std::string(p.type == ScriptProperty::Number ? "float " : p.type == ScriptProperty::Bool ? "bool " : "float4 ") + p.name + " : packoffset(c" + std::to_string(slot++) + ");\n";
    }
    if (slot) source += "cbuffer Properties : register(b2) {\n" + buffer + "};\n";
    source += "#line 1 \"" + file + "\"\n" + s.code + "\n#line 1 \"4DSpace.hlsl\"\n" + kShaderMain;
    std::vector<D3D_SHADER_MACRO> macros; auto define = [&](bool on, const char* name) { if (on) macros.push_back({ name, "1" }); };
    define(portable, "PORTABLE"); define(s.fullscreen, "FULLSCREEN"); define(!s.fullscreen, "CUSTOM"); define(!s.fullscreen && sprite, "SPRITE"); define(!s.fullscreen && clipped, "CLIPPED"); macros.push_back({});
    ComPtr<ID3DBlob> err;
    HRESULT hr = D3DCompile(source.data(), source.size(), "4DSpace.hlsl", macros.data(), nullptr, s.fullscreen ? "EffectPS" : "SlicePS", "ps_5_0", quick ? D3DCOMPILE_SKIP_OPTIMIZATION : D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err);
    if (SUCCEEDED(hr)) return true;
    std::string text = err ? std::string((const char*)err->GetBufferPointer()) : "it does not compile"; line = 1; error.clear();
    for (size_t b = 0; b < text.size();) {      // "...Name.hlsl(12,5-9): error X3004: undeclared identifier 'foo'"
        size_t e = std::min(text.find('\n', b), text.size()); std::string l = text.substr(b, e - b); b = e + 1;
        size_t at = l.find(": error "); if (at == std::string::npos) continue;
        size_t f = l.rfind(file + "(", at), m = l.find(": ", at + 8);
        if (f != std::string::npos) line = atoi(l.c_str() + f + file.size() + 1);
        error = l.substr(m == std::string::npos ? at + 2 : m + 2); while (!error.empty() && (unsigned char)error.back() < 32) error.pop_back();
        break;
    }
    if (error.empty()) error = text;
    return false;
}
bool Renderer::CheckShader(const std::string& name, const ShaderInfo& info, std::string& error, int& line) {
    ComPtr<ID3DBlob> b; return CompileCustom(info, name, false, false, true, b, error, line);
}
bool Renderer::Portable(const std::vector<std::string>& names, Json& out, std::string& error, bool vulkan) {
    Json vs = Json::MakeObject(), ps = Json::MakeObject(); std::string glsl;
    auto add = [&](Json& to, const char* key, const char* entry, const char* target, std::initializer_list<const char*> defines) {
        std::vector<D3D_SHADER_MACRO> m{ { "PORTABLE", "1" } }; for (auto* d : defines) m.push_back({ d, "1" }); m.push_back({}); ComPtr<ID3DBlob> b;
        if (!Compile(entry, target, b, m.data()) || !ToGlsl(b.Get(), glsl, error, vulkan)) { error = std::string("the built-in shader ") + entry + " could not be translated: " + error; return false; }
        to.Set(key, glsl); return true;
    };
    if (!add(vs, "mesh", "FlatVS", "vs_5_0", {}) || !add(vs, "shadow", "FlatShadowVS", "vs_5_0", {}) || !add(vs, "sprite", "SpriteVS", "vs_5_0", { "SPRITE" }) || !add(vs, "line", "LineVS", "vs_5_0", {}) || !add(vs, "full", "FullVS", "vs_5_0", {}) ||
        !add(ps, "solid", "SlicePS", "ps_5_0", {}) || !add(ps, "clipped", "SlicePS", "ps_5_0", { "CLIPPED" }) || !add(ps, "sprite", "SlicePS", "ps_5_0", { "SPRITE" }) || !add(ps, "spriteClipped", "SlicePS", "ps_5_0", { "SPRITE", "CLIPPED" }) ||
        !add(ps, "line", "WirePS", "ps_5_0", {}) || !add(ps, "sky", "SkyPS", "ps_5_0", {}) || !add(ps, "nothing", "NothingPS", "ps_5_0", {})) return false;
    for (auto& n : names) {
        auto* info = Shaders::Find(n); if (!info || !info->ok) continue;
        for (int k = 0; k < (info->fullscreen ? 1 : 4); k++) {
            ComPtr<ID3DBlob> b; int line = 0; if (!CompileCustom(*info, n, k & 1, k & 2, false, b, error, line, true)) return false;
            if (!ToGlsl(b.Get(), glsl, error, vulkan)) { error = "the shader '" + n + "' could not be translated: " + error; return false; }
            ps.Set(n + (k & 1 ? "|clipped" : "") + (k & 2 ? "|sprite" : ""), glsl);
        }
    }
    out = Json::MakeObject(); out.Set("vs", std::move(vs)); out.Set("ps", std::move(ps)); return true;
}
ID3D11PixelShader* Renderer::Custom(const std::string& name, bool fullscreen, bool clipped, bool sprite) {
    auto* info = Shaders::Find(name); if (!info || !info->ok || info->fullscreen != fullscreen) return nullptr;
    auto& e = customs[name + (clipped ? "|clipped" : "") + (sprite ? "|sprite" : "")];
    if (e.version != info->version) {
        ComPtr<ID3DBlob> b; std::string error; int line = 0; e.version = info->version; e.ps.Reset();
        if (CompileCustom(*info, name, clipped, sprite, false, b, error, line)) dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &e.ps); else Shaders::Fail(name, error, line, line > 0 && line <= (int)info->lineNodes.size() ? info->lineNodes[line - 1] : 0);
    }
    return e.ps.Get();
}
void Renderer::BindProperties(const std::string& shader, const std::vector<ScriptProperty>& values, bool linear) {
    auto* info = Shaders::Find(shader); if (!info) return;
    PropertyData data; std::vector<std::string> names; RenderData::Properties(*info, values, linear, data, names); ID3D11ShaderResourceView* images[Shaders::kMaxTextures] = {};
    for (size_t i = 0; i < names.size() && i < Shaders::kMaxTextures; i++) { auto view = Texture(names[i]); images[i] = !view.color ? white.Get() : linear ? view.color : view.raw; }
    Update(propertyCB.Get(), data); ctx->PSSetConstantBuffers(2, 1, propertyCB.GetAddressOf()); ctx->PSSetShaderResources(6, Shaders::kMaxTextures, images);
}
const Surface& Renderer::Visible(const DrawItem& it) {
    const Surface& s = it.material->Look();
    bool lost = !s.texture.empty() && s.texture[0] != '@' && !Texture(s.texture).color;
    if (!lost && !s.shader.empty()) lost = !Custom(s.shader, false, Clipped(s), it.particles != nullptr);
    return lost ? Materials::Missing() : s;
}
ID3D11DepthStencilState* Renderer::DepthState(const Surface& s) {
    bool write = !s.SeeThrough() && s.depth != Surface::OnlyBehind && s.stencil != Surface::StencilWriteInvisible, behind = s.depth == Surface::OnlyBehind;
    auto& state = depthStates[s.stencil * 4 + (write ? 2 : 0) + (behind ? 1 : 0)];
    if (!state) {
        D3D11_DEPTH_STENCIL_DESC d{}; d.DepthEnable = TRUE; d.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO; d.DepthFunc = behind ? D3D11_COMPARISON_GREATER : D3D11_COMPARISON_LESS_EQUAL;
        d.StencilEnable = s.stencil != Surface::NoStencil; d.StencilReadMask = 0xFF; d.StencilWriteMask = s.stencil == Surface::StencilWrite || s.stencil == Surface::StencilWriteInvisible ? 0xFF : 0;
        d.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, d.StencilWriteMask ? D3D11_STENCIL_OP_REPLACE : D3D11_STENCIL_OP_KEEP, s.stencil == Surface::StencilInside ? D3D11_COMPARISON_EQUAL : s.stencil == Surface::StencilOutside ? D3D11_COMPARISON_NOT_EQUAL : D3D11_COMPARISON_ALWAYS };
        d.BackFace = d.FrontFace; dev->CreateDepthStencilState(&d, &state);
    }
    return state.Get();
}
ID3D11Predicate* Renderer::Ask(Behind& b, const RenderData::SliceBox& box) {
    const int i = b.next; if (!b.ask[i]) { D3D11_QUERY_DESC d{ D3D11_QUERY_OCCLUSION_PREDICATE, 0 }; if (FAILED(dev->CreatePredicate(&d, &b.ask[i]))) return nullptr; }
    b.next = (i + 1) % 4; b.open[i] = true; const Vec4 ends[2] = { box.low, box.high }; Update(boxCB.Get(), ends); ID3D11Buffer* cb = boxCB.Get();
    ctx->IASetInputLayout(nullptr); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->VSSetShader(boxVs.Get(), nullptr, 0); ctx->VSSetConstantBuffers(3, 1, &cb); ctx->GSSetShader(nullptr, nullptr, 0); ctx->PSSetShader(nullptr, nullptr, 0);
    ctx->OMSetBlendState(blendNothing.Get(), nullptr, ~0u); ctx->OMSetDepthStencilState(depthRead.Get(), 0); ctx->Begin(b.ask[i].Get()); ctx->Draw(36, 0); ctx->End(b.ask[i].Get()); return b.ask[i].Get();
}
void Renderer::DrawParticles(const DrawItem& it, const Camera4& cam, const Surface& m) {
    static std::vector<SpriteData> list; RenderData::Sprites(it, cam, m, list); if (list.empty()) return;
    if (list.size() > spriteCapacity) {
        spriteCapacity = (UINT)list.size() * 2; spriteBuffer.Reset(); spriteSrv.Reset();
        D3D11_BUFFER_DESC d{}; d.ByteWidth = spriteCapacity * sizeof(SpriteData); d.Usage = D3D11_USAGE_DYNAMIC; d.BindFlags = D3D11_BIND_SHADER_RESOURCE; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; d.StructureByteStride = sizeof(SpriteData);
        dev->CreateBuffer(&d, nullptr, &spriteBuffer); if (spriteBuffer) dev->CreateShaderResourceView(spriteBuffer.Get(), nullptr, &spriteSrv);
    }
    D3D11_MAPPED_SUBRESOURCE map; if (!spriteBuffer || FAILED(ctx->Map(spriteBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { spriteCapacity = 0; return; }
    memcpy(map.pData, list.data(), list.size() * sizeof(SpriteData)); ctx->Unmap(spriteBuffer.Get(), 0);
    ctx->IASetInputLayout(nullptr); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->VSSetShader(spriteVs.Get(), nullptr, 0); ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(m.shader.empty() ? (Clipped(m) ? spriteClipped.Get() : sprite.Get()) : Custom(m.shader, false, Clipped(m), true), nullptr, 0);
    ctx->VSSetShaderResources(0, 1, spriteSrv.GetAddressOf()); ctx->Draw((UINT)list.size() * 6, 0);
    ID3D11ShaderResourceView* none = nullptr; ctx->VSSetShaderResources(0, 1, &none);
}
void Renderer::ApplyEffects(RenderTarget& t, const RenderOptions& opt) {
    for (auto* e : opt.effects) {
        if (e->shader.empty()) continue;
        auto* ps = Custom(e->shader, true, false); if (!ps || !t.spareRtv || !t.depthSrv || !t.stencilSrv) continue;
        ID3D11ShaderResourceView* in[] = { nullptr, nullptr, nullptr }; ctx->PSSetShaderResources(3, 3, in);
        ctx->OMSetRenderTargets(1, t.spareRtv.GetAddressOf(), nullptr); ctx->OMSetDepthStencilState(depthOff.Get(), 0);
        in[0] = t.srv.Get(); in[1] = t.depthSrv.Get(); in[2] = t.stencilSrv.Get(); ctx->PSSetShaderResources(3, 3, in);
        Bind(sky, nullptr, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->PSSetShader(ps, nullptr, 0); BindProperties(e->shader, e->properties, false);
        ID3D11SamplerState* samplers[] = { smooth.Get(), clampSampler.Get() }; ctx->PSSetSamplers(1, 2, samplers);
        ctx->Draw(3, 0);
        std::swap(t.resolved, t.spare); std::swap(t.srv, t.spareSrv); std::swap(t.resolvedRtv, t.spareRtv);
    }
    ID3D11ShaderResourceView* none[7] = {}; ctx->PSSetShaderResources(3, 7, none);
}

bool Renderer::Init(ID3D11Device* device, ID3D11DeviceContext* context) {
    dev = device; ctx = context;
    ComPtr<ID3DBlob> sliceVs, wireVs;
    auto make = [&](Shader& s, const char* vs, const char* gs, const char* ps, ComPtr<ID3DBlob>* keep) {
        ComPtr<ID3DBlob> b;
        if (!Compile(vs, "vs_5_0", b)) return false;
        dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &s.vs);
        if (keep) *keep = b;
        if (gs) { b.Reset(); if (!Compile(gs, "gs_5_0", b)) return false; dev->CreateGeometryShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &s.gs); }
        if (ps) { b.Reset(); if (!Compile(ps, "ps_5_0", b)) return false; dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &s.ps); }
        return true;
    };
    if (!make(slice, "SliceVS", "SliceGS", "SlicePS", &sliceVs) || !make(shadow, "SliceVS", "ShadowGS", nullptr, nullptr) ||
        !make(wire, "WireVS", "WireGS", "WirePS", &wireVs) || !make(sky, "FullVS", nullptr, "SkyPS", nullptr) ||
        !make(grid, "FullVS", nullptr, "GridPS", nullptr)) return false;
    { ComPtr<ID3DBlob> b; const D3D_SHADER_MACRO clipped[] = { { "CLIPPED", "1" }, {} }; if (!Compile("SlicePS", "ps_5_0", b, clipped)) return false; dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &sliceClipped);
      const D3D_SHADER_MACRO plain[] = { { "SPRITE", "1" }, {} }, both[] = { { "SPRITE", "1" }, { "CLIPPED", "1" }, {} };
      if (!Compile("SpriteVS", "vs_5_0", b, plain)) return false; dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &spriteVs);
      if (!Compile("SlicePS", "ps_5_0", b, plain)) return false; dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &sprite);
      if (!Compile("SlicePS", "ps_5_0", b, both)) return false; dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &spriteClipped); }

    { ComPtr<ID3DBlob> b; const D3D_SHADER_MACRO flat[] = { { "PORTABLE", "1" }, {} };
      if (!Compile("KeepVS", "vs_5_0", b)) return false; dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &keepVs);
      if (!Compile("KeepGS", "gs_5_0", b)) return false; const D3D11_SO_DECLARATION_ENTRY out[] = { { 0, "POSITION", 0, 0, 4, 0 }, { 0, "NORMAL", 0, 0, 4, 0 }, { 0, "TEXCOORD", 0, 0, 4, 0 } }; const UINT stride = sizeof(Vertex4);
      dev->CreateGeometryShaderWithStreamOutput(b->GetBufferPointer(), b->GetBufferSize(), out, 3, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &keepGs);
      if (!Compile("FlatVS", "vs_5_0", b, flat)) return false; dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &flatVs);
      if (!Compile("FlatShadowVS", "vs_5_0", b, flat)) return false; dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &flatShadowVs); }

    { ComPtr<ID3DBlob> b; if (!Compile("BoxVS", "vs_5_0", b)) return false; dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &boxVs);
      D3D11_BUFFER_DESC d{ 2 * sizeof(Vec4), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE }; dev->CreateBuffer(&d, nullptr, &boxCB); }

    { ComPtr<ID3DBlob> b; D3D11_BUFFER_DESC d{ 32, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
      if (dev->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0 && Compile("BendCS", "cs_5_0", b) && SUCCEEDED(dev->CreateBuffer(&d, nullptr, &bendCB))) dev->CreateComputeShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &bendCs); BendOnCard = bendCs != nullptr; }

    PrepareMesh = [device = ComPtr<ID3D11Device>(dev)](const Mesh4D& m) -> std::shared_ptr<void> { return std::make_shared<GpuMesh>(Load(device.Get(), m, true)); };
    D3D11_INPUT_ELEMENT_DESC il[] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                                      { "NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                                      { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    dev->CreateInputLayout(il, 3, sliceVs->GetBufferPointer(), sliceVs->GetBufferSize(), &meshLayout);
    dev->CreateInputLayout(il, 1, wireVs->GetBufferPointer(), wireVs->GetBufferSize(), &edgeLayout);

    D3D11_BUFFER_DESC bd{ sizeof(FrameData), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
    dev->CreateBuffer(&bd, nullptr, &frameCB);
    bd.ByteWidth = sizeof(ObjectData);
    dev->CreateBuffer(&bd, nullptr, &objectCB);
    bd.ByteWidth = sizeof(Vec4) * Shaders::kMaxProperties;
    dev->CreateBuffer(&bd, nullptr, &propertyCB);

    D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; rd.MultisampleEnable = TRUE;
    dev->CreateRasterizerState(&rd, &raster);
    rd.SlopeScaledDepthBias = 1.5f; rd.DepthClipEnable = FALSE;
    dev->CreateRasterizerState(&rd, &rasterShadow);

    D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    dev->CreateDepthStencilState(&dd, &depthOn);
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dev->CreateDepthStencilState(&dd, &depthRead);
    dd.DepthEnable = FALSE;
    dev->CreateDepthStencilState(&dd, &depthOff);

    D3D11_BLEND_DESC bl{};
    auto& r = bl.RenderTarget[0];
    r.BlendEnable = TRUE; r.SrcBlend = D3D11_BLEND_SRC_ALPHA; r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOp = D3D11_BLEND_OP_ADD;
    r.SrcBlendAlpha = D3D11_BLEND_ONE; r.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    r.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    dev->CreateBlendState(&bl, &blendAlpha);
    r.DestBlend = D3D11_BLEND_ONE; r.SrcBlendAlpha = D3D11_BLEND_ZERO; r.DestBlendAlpha = D3D11_BLEND_ONE; dev->CreateBlendState(&bl, &blendAdd);
    r.RenderTargetWriteMask = 0; dev->CreateBlendState(&bl, &blendNothing);

    D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    dev->CreateSamplerState(&sd, &shadowSampler);
    sd = {}; sd.Filter = D3D11_FILTER_ANISOTROPIC; sd.MaxAnisotropy = 8; sd.MaxLOD = D3D11_FLOAT32_MAX;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    dev->CreateSamplerState(&sd, &smooth);
    sd.Filter = D3D11_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR; sd.MaxAnisotropy = 1;
    dev->CreateSamplerState(&sd, &pixelated);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    dev->CreateSamplerState(&sd, &clampSampler);
    { D3D11_TEXTURE2D_DESC w{}; w.Width = w.Height = w.MipLevels = w.ArraySize = 1; w.Format = DXGI_FORMAT_R8G8B8A8_UNORM; w.SampleDesc.Count = 1; w.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      const uint32_t pixel = 0xFFFFFFFF; D3D11_SUBRESOURCE_DATA data{ &pixel, 4 }; ComPtr<ID3D11Texture2D> one; dev->CreateTexture2D(&w, &data, &one); if (one) dev->CreateShaderResourceView(one.Get(), nullptr, &white); }

    D3D11_TEXTURE2D_DESC td{}; td.Width = td.Height = kShadowSize; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R32_TYPELESS;
    td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;
    dev->CreateTexture2D(&td, nullptr, &tex);
    if (!tex) return false;
    D3D11_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format = DXGI_FORMAT_D32_FLOAT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    dev->CreateDepthStencilView(tex.Get(), &dv, &shadowDsv);
    D3D11_SHADER_RESOURCE_VIEW_DESC sv{}; sv.Format = DXGI_FORMAT_R32_FLOAT; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(tex.Get(), &sv, &shadowSrv);
    return frameCB && objectCB && meshLayout && edgeLayout;
}

void Renderer::Resize(RenderTarget& t, int w, int h) {
    w = std::clamp(w, 8, 8192); h = std::clamp(h, 8, 8192);
    if (t.width == w && t.height == h) return;
    t = {}; t.width = w; t.height = h;
    D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = kSamples; d.BindFlags = D3D11_BIND_RENDER_TARGET;
    dev->CreateTexture2D(&d, nullptr, &t.color);
    if (t.color) dev->CreateRenderTargetView(t.color.Get(), nullptr, &t.rtv);
    d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    dev->CreateTexture2D(&d, nullptr, &t.resolved);
    if (t.resolved) { dev->CreateShaderResourceView(t.resolved.Get(), nullptr, &t.srv); dev->CreateRenderTargetView(t.resolved.Get(), nullptr, &t.resolvedRtv); }
    d.SampleDesc.Count = kSamples; d.Format = DXGI_FORMAT_R32G8X24_TYPELESS; d.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    dev->CreateTexture2D(&d, nullptr, &t.depth);
    if (!t.depth) return;
    D3D11_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
    dev->CreateDepthStencilView(t.depth.Get(), &dv, &t.dsv);
    D3D11_SHADER_RESOURCE_VIEW_DESC sv{}; sv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
    dev->CreateShaderResourceView(t.depth.Get(), &sv, &t.depthSrv);
    sv.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT; dev->CreateShaderResourceView(t.depth.Get(), &sv, &t.stencilSrv);
}

void Renderer::LoadTexture(const std::string& name, GpuTexture& t) {
    std::string path = Assets::Root() + "/textures/" + name; std::error_code ec; Image im; t = {};
    auto time = std::filesystem::last_write_time(std::filesystem::u8path(path), ec); t.time = ec ? 0 : (long long)time.time_since_epoch().count();
    if (!Assets::SafeName(name) || ec || !LoadImageFile(path, im)) { LOG_ERROR("Texture '%s' %s", name.c_str(), ec ? "was not found" : "could not be read"); return; }
    D3D11_TEXTURE2D_DESC d{}; d.Width = im.width; d.Height = im.height; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> tex; if (FAILED(dev->CreateTexture2D(&d, nullptr, &tex))) { LOG_ERROR("Texture '%s' does not fit into graphics memory", name.c_str()); return; }
    ctx->UpdateSubresource(tex.Get(), 0, nullptr, im.rgba.data(), im.width * 4, 0);
    D3D11_SHADER_RESOURCE_VIEW_DESC v{}; v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; v.Texture2D.MipLevels = (UINT)-1;
    v.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; dev->CreateShaderResourceView(tex.Get(), &v, &t.color);
    v.Format = DXGI_FORMAT_R8G8B8A8_UNORM; dev->CreateShaderResourceView(tex.Get(), &v, &t.raw);
    if (t.color) ctx->GenerateMips(t.color.Get());
    t.width = im.width; t.height = im.height;
}
TextureView Renderer::Texture(const std::string& name) {
    if (name.empty()) return {}; if (name[0] == '@') { auto p = pictures.find(name); return p == pictures.end() ? TextureView() : p->second; }
    auto it = textures.find(name);
    if (it == textures.end()) { it = textures.emplace(name, GpuTexture()).first; LoadTexture(name, it->second); }
    auto& t = it->second; return { t.color.Get(), t.raw.Get(), t.width, t.height };
}
bool Renderer::RefreshTextures() {
    bool any = false;
    for (auto& t : textures) {
        std::error_code ec; auto f = std::filesystem::last_write_time(std::filesystem::u8path(Assets::Root() + "/textures/" + t.first), ec);
        if ((ec ? 0 : (long long)f.time_since_epoch().count()) != t.second.time) { LoadTexture(t.first, t.second); any = true; }
    }
    return any;
}

ComPtr<ID3D11ShaderResourceView> Renderer::List(const void* data, size_t count, UINT stride, ComPtr<ID3D11Buffer>* keep) {      // keep: it will be written again
    D3D11_BUFFER_DESC d{ (UINT)(std::max<size_t>(count, 1) * stride), keep ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE }; d.CPUAccessFlags = keep ? D3D11_CPU_ACCESS_WRITE : 0; d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; d.StructureByteStride = stride;
    ComPtr<ID3D11Buffer> b; ComPtr<ID3D11ShaderResourceView> v; D3D11_SUBRESOURCE_DATA s{ data }; if (FAILED(dev->CreateBuffer(&d, data ? &s : nullptr, &b)) || FAILED(dev->CreateShaderResourceView(b.Get(), nullptr, &v))) return nullptr; if (keep) *keep = b; return v;
}
bool Renderer::Bend(const Mesh4D& m, GpuMesh& g, bool edges) {
    auto* b = dynamic_cast<const ModelBend*>(m.bend.get()); if (!b || !bendCs || (edges ? !g.edgesOut : !g.vbOut)) return false; const ModelRig& rig = *b->rig;
    if (rig.verts.size() != m.verts.size() || rig.edges.size() != m.edges.size()) return false;
    if (!rig.loaded) {
        struct Corner { Vec4 p, n, core; int joint[4]; float part[4]; }; std::vector<Corner> corners; for (auto& c : rig.corners) { Corner q{ c.p, c.n, c.core, {}, {} }; q.core.w = c.reach; for (int i = 0; i < 4; i++) { q.joint[i] = std::max(c.weight.joint[i], 0); q.part[i] = c.weight.part[i]; } corners.push_back(q); }
        std::vector<Vec4> uvs; for (auto& v : m.verts) uvs.push_back(v.t); auto d = std::make_shared<BendData>(); d->corners = List(corners.data(), corners.size(), sizeof(Corner)); d->from = List(rig.verts.data(), rig.verts.size(), 8); d->stations = List(rig.stations.data(), rig.stations.size(), sizeof(Station)); d->uvs = List(uvs.data(), uvs.size(), 16);
        if (!rig.edges.empty()) d->fromEdges = List(rig.edges.data(), rig.edges.size(), 8); d->verts = (UINT)rig.verts.size(); d->edges = (UINT)rig.edges.size(); if (!d->corners || !d->from || !d->stations || !d->uvs) return false; rig.loaded = d;
    }
    auto& d = *(const BendData*)rig.loaded.get(); const size_t per = b->joints[0].size(), lists = b->centers.size(), rows = per * lists * 3;
    if (bendRoom < rows) { bendJointsSrv = List(nullptr, rows, 16, &bendJoints); bendRoom = bendJointsSrv ? rows : 0; } if (centerRoom < lists) { bendCentersSrv = List(nullptr, lists, 16, &bendCenters); centerRoom = bendCentersSrv ? lists : 0; } if (!bendJointsSrv || !bendCentersSrv) return false;
    D3D11_MAPPED_SUBRESOURCE s; if (FAILED(ctx->Map(bendJoints.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &s))) return false; Vec4* to = (Vec4*)s.pData; for (size_t k = 0; k < lists; k++) for (auto& j : b->joints[k]) for (int i = 0; i < 3; i++) *to++ = { j.m[i][0], j.m[i][1], j.m[i][2], j.t[i] }; ctx->Unmap(bendJoints.Get(), 0);
    if (FAILED(ctx->Map(bendCenters.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &s))) return false; memcpy(s.pData, b->centers.data(), lists * sizeof(Vec4)); ctx->Unmap(bendCenters.Get(), 0);
    const UINT count = edges ? d.edges : d.verts, info[8] = { count, (UINT)per, b->joints.size() < rig.stations.size(), rig.body, edges }; Update(bendCB.Get(), info); if (!count) return true;
    ID3D11ShaderResourceView* in[6] = { d.corners.Get(), edges ? d.fromEdges.Get() : d.from.Get(), d.stations.Get(), bendJointsSrv.Get(), bendCentersSrv.Get(), d.uvs.Get() }; ID3D11UnorderedAccessView* out = edges ? g.edgesOut.Get() : g.vbOut.Get(); ID3D11Buffer* cb = bendCB.Get();
    ctx->CSSetShader(bendCs.Get(), nullptr, 0); ctx->CSSetConstantBuffers(0, 1, &cb); ctx->CSSetShaderResources(0, 6, in); ctx->CSSetUnorderedAccessViews(0, 1, &out, nullptr); ctx->Dispatch((count + 63) / 64, 1, 1); out = nullptr; ctx->CSSetUnorderedAccessViews(0, 1, &out, nullptr); return true;
}
Renderer::GpuMesh& Renderer::Upload(const Mesh4D& m, bool edges) {
    auto it = meshes.find(&m);
    if (m.bend && bendCs) {
        const bool fits = it != meshes.end() && it->second.vbOut && it->second.rest == m.rest && it->second.indexCount == m.tets.size() && it->second.edgeVerts == m.edges.size();
        if (!fits) { GpuMesh g = Load(dev, m, true, true); g.version = 0; meshes[&m] = g; it = meshes.find(&m); } auto& g = it->second; g.used = 0;
        if ((g.version == m.version || Bend(m, g, false)) && (!edges || g.edgesVersion == m.version || Bend(m, g, true))) { g.version = m.version; if (edges) g.edgesVersion = m.version; return g; }
    }
    if (m.bend && (it == meshes.end() || it->second.version != m.version || (edges && it->second.vbOut && it->second.edgesVersion != m.version))) { Settle(m); if (it != meshes.end()) it->second.version = 0; }
    if (edges && it != meshes.end() && it->second.vbOut && it->second.edgesVersion != m.version) it->second.version = 0;       // only the vertices have been moved so far
    if (it != meshes.end() && it->second.version == m.version) { it->second.used = 0; return it->second; }
    if (it != meshes.end() && m.version && m.rest && it->second.version && it->second.rest == m.rest && it->second.indexCount == m.tets.size() && it->second.edgeVerts == m.edges.size()) {      // the same model in another pose
        auto put = [&](ID3D11Buffer* b, const void* data, size_t bytes) { D3D11_BUFFER_DESC d; if (!b) return bytes == 0; b->GetDesc(&d); if (d.Usage == D3D11_USAGE_DEFAULT && d.ByteWidth == bytes) { ctx->UpdateSubresource(b, 0, nullptr, data, 0, 0); return true; } D3D11_MAPPED_SUBRESOURCE s; if (d.ByteWidth != bytes || FAILED(ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &s))) return false; memcpy(s.pData, data, bytes); ctx->Unmap(b, 0); return true; };
        if (put(it->second.vb.Get(), m.verts.data(), m.verts.size() * sizeof(Vertex4)) && put(it->second.edges.Get(), m.edges.data(), m.edges.size() * sizeof(Vec4))) { it->second.version = it->second.edgesVersion = m.version; it->second.used = 0; return it->second; }
    }
    if (m.loaded) { GpuMesh g = *(const GpuMesh*)m.loaded.get(); if (g.version == m.version) return meshes[&m] = g; }
    return meshes[&m] = Load(dev, m, false);
}
Renderer::GpuMesh Renderer::Load(ID3D11Device* dev, const Mesh4D& m, bool still, bool filled) {          // still: it will not change any more. From any thread
    GpuMesh g; g.version = g.edgesVersion = m.version; g.rest = m.rest;         // filled: by a shader
    auto make = [&](const void* data, size_t bytes, UINT bind, ComPtr<ID3D11Buffer>& out) {
        if (!bytes) return;
        D3D11_BUFFER_DESC d{ (UINT)bytes, D3D11_USAGE_IMMUTABLE, bind }; if (m.version && !still && bind == D3D11_BIND_VERTEX_BUFFER) { d.Usage = D3D11_USAGE_DYNAMIC; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; }
        if (filled && bind == D3D11_BIND_VERTEX_BUFFER) { d.Usage = D3D11_USAGE_DEFAULT; d.CPUAccessFlags = 0; d.BindFlags |= D3D11_BIND_UNORDERED_ACCESS; d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS; }
        D3D11_SUBRESOURCE_DATA s{ data };
        dev->CreateBuffer(&d, &s, &out);
    };
    make(m.verts.data(), m.verts.size() * sizeof(Vertex4), D3D11_BIND_VERTEX_BUFFER, g.vb);
    make(m.tets.data(), m.tets.size() * 4, D3D11_BIND_INDEX_BUFFER, g.ib);
    make(m.edges.data(), m.edges.size() * sizeof(Vec4), D3D11_BIND_VERTEX_BUFFER, g.edges);
    g.indexCount = (UINT)m.tets.size(); g.edgeVerts = (UINT)m.edges.size();
    auto writable = [&](ID3D11Buffer* b, size_t bytes, ComPtr<ID3D11UnorderedAccessView>& out) { if (!b) return; D3D11_UNORDERED_ACCESS_VIEW_DESC d{}; d.Format = DXGI_FORMAT_R32_TYPELESS; d.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; d.Buffer.NumElements = (UINT)(bytes / 4); d.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW; dev->CreateUnorderedAccessView(b, &d, &out); };
    if (filled) { g.edgesVersion = 0; writable(g.vb.Get(), m.verts.size() * sizeof(Vertex4), g.vbOut); writable(g.edges.Get(), m.edges.size() * sizeof(Vec4), g.edgesOut); }
    return g;
}

void Renderer::Bind(const Shader& s, ID3D11InputLayout* layout, D3D11_PRIMITIVE_TOPOLOGY topology) {
    ctx->VSSetShader(s.vs.Get(), nullptr, 0);
    ctx->GSSetShader(s.gs.Get(), nullptr, 0);
    ctx->PSSetShader(s.ps.Get(), nullptr, 0);
    ctx->IASetInputLayout(layout);
    ctx->IASetPrimitiveTopology(topology);
}

void Renderer::SetObject(const DrawItem& it, const Camera4& cam, const float wireParams[4], const Vec4& wireColor) {
    const Surface* m = it.material ? &Visible(it) : nullptr; TextureView image, bump;
    if (m) {
        image = Texture(m->texture); bump = Texture(m->normalMap); ID3D11ShaderResourceView* srv[] = { image.color, bump.raw }; ctx->PSSetShaderResources(1, 2, srv);
        ctx->PSSetSamplers(1, 1, m->pixelated ? pixelated.GetAddressOf() : smooth.GetAddressOf());
    }
    ObjectData o = RenderData::Object(it, cam, m, image.color != nullptr, bump.raw != nullptr, wireParams, wireColor);
    Update(objectCB.Get(), o);
}



void Renderer::KeepCuts(const RenderTarget& t, const std::vector<DrawItem>& items, const Camera4& cam) {
    constexpr size_t kSmall = 2000, kMost = 600u << 20, kCount = 120000, kBends = 400000;        // below that many tetrahedra cutting is quicker than changing buffers; bytes in all
    cutOf.assign(items.size(), nullptr); if (!keepGs || !keepVs || !flatVs || !flatShadowVs) return; size_t bytes = 0;
    for (size_t i = 0; i < kept.size();) if (++kept[i]->used > 240) { kept[i] = std::move(kept.back()); kept.pop_back(); } else { kept[i]->taken = false; bytes += kept[i]->room * sizeof(Vertex4); i++; }
    if (cutSizes.size() > 500) cutSizes.clear(); struct Want { RenderData::Plane plane; KeptCut* cut; const DrawItem* it; int uses; }; std::vector<Want> wants; std::vector<int> of(items.size(), -1);
    for (size_t i = 0; i < items.size(); i++) {
        auto& it = items[i]; if (!it.mesh || !it.material || it.mesh->tets.size() < kSmall * 4 || !RenderData::InSlice(it, cam)) continue; const auto plane = RenderData::PlaneOf(it, cam); int w = 0;
        while (w < (int)wants.size() && (wants[w].it->mesh != it.mesh || !wants[w].plane.Is(plane, it.mesh->radius))) w++;
        if (w == (int)wants.size()) wants.push_back({ plane, nullptr, &it, 0 }); of[i] = w; wants[w].uses += it.castShadow ? 2 : 1;
    }
    for (auto& w : wants) for (auto& k : kept) if (k->mesh == w.it->mesh && k->version == w.it->mesh->version && !k->taken && k->plane.Is(w.plane, k->mesh->radius)) { k->taken = true; w.cut = k.get(); break; }
    // Counting takes time. When a lot of new meshes appear at once, as when something breaks, the rest is drawn without until it has its turn. Those that are drawn most come first.
    std::vector<Want*> order; for (auto& w : wants) if (!w.cut && w.uses >= 2) order.push_back(&w); std::stable_sort(order.begin(), order.end(), [](const Want* a, const Want* b) { return a->uses > b->uses; }); size_t counted = 0;
    bool bound = false; const float noWire[4] = { 0, 1, 1, 1 };
    for (Want* next : order) {
        Want& w = *next; const Mesh4D& m = *w.it->mesh; const bool bends = m.bend && bendCs; if (bends && m.tets.size() > kBends) continue; if (!bends && !m.layers && (m.version || !cutSizes[&m].Ready(m, w.plane))) { const size_t n = m.tets.size() / 4; if (counted && counted + n > kCount) continue; counted += n; }
        const size_t corners = bends ? m.tets.size() * 3 / 2 : m.version ? RenderData::CountSlice(m, w.plane) : cutSizes[&m].For(m, w.plane), need = corners + corners / 50 + 192; KeptCut* best = nullptr;       // rounding may differ a little on the graphics card
        for (auto& k : kept) if (!k->taken && k->view == &t && k->room >= need && k->room < need * 4 && (!best || k->room < best->room)) best = k.get();      // of an earlier picture of the same view
        if (!best) {
            if (bytes + need * 5 / 4 * sizeof(Vertex4) > kMost) continue; auto k = std::make_unique<KeptCut>(); k->room = need * 5 / 4; D3D11_BUFFER_DESC d{ (UINT)(k->room * sizeof(Vertex4)), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_STREAM_OUTPUT };
            if (FAILED(dev->CreateBuffer(&d, nullptr, &k->vb))) continue; bytes += d.ByteWidth; best = k.get(); kept.push_back(std::move(k));
        }
        best->mesh = &m; best->version = m.version; best->plane = w.plane; best->corners = corners; best->view = &t; best->taken = true; w.cut = best;
        if (!bound) { bound = true; ID3D11Buffer* none = nullptr; UINT zero = 0; ctx->IASetVertexBuffers(0, 1, &none, &zero, &zero); ctx->IASetInputLayout(meshLayout.Get()); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ); ctx->VSSetShader(keepVs.Get(), nullptr, 0); ctx->GSSetShader(keepGs.Get(), nullptr, 0); ctx->PSSetShader(nullptr, nullptr, 0); ctx->OMSetRenderTargets(0, nullptr, nullptr); ctx->OMSetDepthStencilState(depthOff.Get(), 0); }
        DrawItem alone; alone.mesh = w.it->mesh; alone.world = w.it->world; alone.rotation = w.it->rotation; alone.scale = w.it->scale; SetObject(alone, cam, noWire, {});
        GpuMesh& g = Upload(m); UINT stride = sizeof(Vertex4), off = 0; ctx->IASetVertexBuffers(0, 1, g.vb.GetAddressOf(), &stride, &off); ctx->IASetIndexBuffer(g.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        ctx->SOSetTargets(1, best->vb.GetAddressOf(), &off); const auto span = RenderData::SpanOf(m, w.plane); ctx->DrawIndexed(span.count, span.first, 0);
    }
    if (bound) { ID3D11Buffer* none = nullptr; UINT zero = 0; ctx->SOSetTargets(1, &none, &zero); ctx->GSSetShader(nullptr, nullptr, 0); }
    for (size_t i = 0; i < items.size(); i++) if (of[i] >= 0) if ((cutOf[i] = wants[of[i]].cut)) cutOf[i]->used = 0;
}
void Renderer::Render(RenderTarget& t, const Camera4& cam, const Scene& scene, const RenderOptions& opt) {
    RenderOptions o = opt; if (opt.applyEffects) o.effects = RenderData::Effects(scene);
    Render(t, cam, RenderData::Seen(scene, cam, opt, (float)t.width / std::max(t.height, 1)), RenderData::Lights(scene), scene.env, o);
}
void Renderer::Render(RenderTarget& t, const Camera4& cam, const std::vector<DrawItem>& items, const std::vector<const Light*>& lights,
                      const Environment& env, const RenderOptions& opt) {
    for (auto i = meshes.begin(); i != meshes.end();) if (i->second.version && ++i->second.used > 600) i = meshes.erase(i); else ++i;     // of models that moved and are gone
    if (!t.rtv || !t.dsv || !t.resolved) return;
    stats = {};
    bool useShadow; FrameData f = RenderData::Frame(cam, t.width, t.height, lights, env, opt, useShadow);
    Update(frameCB.Get(), f);

    ID3D11Buffer* cbs[] = { frameCB.Get(), objectCB.Get() };
    ctx->VSSetConstantBuffers(0, 2, cbs); ctx->GSSetConstantBuffers(0, 2, cbs); ctx->PSSetConstantBuffers(0, 2, cbs);
    ID3D11ShaderResourceView* none = nullptr;
    ctx->PSSetShaderResources(0, 1, &none);
    const float noWire[4] = { 0, 1, 1, 1 };

    KeepCuts(t, items, cam);
    auto drawTets = [&](const DrawItem& it, const Shader& with) {
        if (auto* k = cutOf[&it - items.data()]) {       // it is cut already
            UINT stride = sizeof(Vertex4), off = 0; if (!k->corners) return; ctx->VSSetShader(&with == &shadow ? flatShadowVs.Get() : flatVs.Get(), nullptr, 0); ctx->GSSetShader(nullptr, nullptr, 0); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->IASetVertexBuffers(0, 1, k->vb.GetAddressOf(), &stride, &off); ctx->DrawAuto(); ctx->VSSetShader(with.vs.Get(), nullptr, 0); ctx->GSSetShader(with.gs.Get(), nullptr, 0); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ); return;
        }
        GpuMesh& g = Upload(*it.mesh);
        UINT stride = sizeof(Vertex4), off = 0;
        ctx->IASetVertexBuffers(0, 1, g.vb.GetAddressOf(), &stride, &off);
        ctx->IASetIndexBuffer(g.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        const auto span = RenderData::SpanOf(*it.mesh, RenderData::PlaneOf(it, cam)); ctx->DrawIndexed(span.count, span.first, 0);
    };
    auto inSlice = [&](const DrawItem& it) { return RenderData::InSlice(it, cam); };

    if (useShadow && !opt.keepShadows) {
        ctx->OMSetRenderTargets(0, nullptr, shadowDsv.Get());
        ctx->ClearDepthStencilView(shadowDsv.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        D3D11_VIEWPORT vp{ 0, 0, (float)kShadowSize, (float)kShadowSize, 0, 1 };
        ctx->RSSetViewports(1, &vp); ctx->RSSetState(rasterShadow.Get());
        ctx->OMSetDepthStencilState(depthOn.Get(), 0);
        Bind(shadow, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
        for (auto& it : items) if (RenderData::CastsShadow(it, cam)) { SetObject(it, cam, noWire, {}); drawTets(it, shadow); }
    }

    ctx->OMSetRenderTargets(1, t.rtv.GetAddressOf(), t.dsv.Get());
    ctx->ClearRenderTargetView(t.rtv.Get(), &opt.background.x);
    ctx->ClearDepthStencilView(t.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1, 0);
    D3D11_VIEWPORT vp{ 0, 0, (float)t.width, (float)t.height, 0, 1 };
    ctx->RSSetViewports(1, &vp); ctx->RSSetState(raster.Get());
    ctx->PSSetShaderResources(0, 1, shadowSrv.GetAddressOf());
    ctx->PSSetSamplers(0, 1, shadowSampler.GetAddressOf());

    if (opt.sky && opt.mode != ViewMode::Projection) {
        ctx->OMSetDepthStencilState(depthOff.Get(), 0);
        Bind(sky, nullptr, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->Draw(3, 0);
    }
    if (opt.mode != ViewMode::Projection) {
        // Order: the material's own number, then stencil masks, then solid objects, then see-through ones from far to near.
        std::vector<RenderData::Entry> list;
        for (auto& it : items) {
            if (!it.material || (!it.particles && !inSlice(it)) || cam.ToView(it.world.t).z < -it.worldRadius) { stats.culled++; continue; }
            RenderData::SliceBox b; if (it.mesh && !it.particles && !RenderData::InPicture(it, cam, f.proj, b)) { stats.culled++; continue; }
            list.push_back(RenderData::MakeEntry(it, Visible(it), cam)); list.back().box = b;
        }
        RenderData::Order(list);
        // Among the solid objects, those that were hidden come last, when all that may be in front of them is there.
        picture++; for (auto i = behind.begin(); i != behind.end();) if (++i->second.used > 240) i = behind.erase(i); else ++i;
        struct Look { Behind* known = nullptr; bool late = false; }; std::vector<Look> looks(list.size()); std::vector<size_t> row; row.reserve(list.size());
        if (opt.occlusion && boxVs && boxCB) {
            std::unordered_map<uint64_t, int> copies;
            for (size_t i = 0; i < list.size(); i++) {
                auto& e = list[i]; const Surface& m = *e.s; if (e.rank != 1 || e.it->particles || !e.it->mesh || e.box.atEye || m.depth != Surface::DepthNormal || m.stencil == Surface::StencilWrite || m.stencil == Surface::StencilWriteInvisible) continue;
                const int copy = copies[e.it->id]++; auto* k = cutOf[e.it - items.data()]; if (k ? k->corners < 600 : e.it->mesh->tets.size() < 2000) continue;       // as quick to draw as to ask
                auto& b = behind[{ &t, e.it->id, copy }]; b.used = 0; looks[i].known = &b;
                for (int q = 0; q < 4; q++) { const int n = (b.next + q) % 4; BOOL seen = TRUE; if (b.open[n] && ctx->GetData(b.ask[n].Get(), &seen, sizeof seen, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) { b.open[n] = false; b.hidden = !seen; b.seen = seen ? b.seen + 1 : 0; } }
                looks[i].late = b.hidden;
            }
        }
        for (size_t i = 0; i < list.size();) {
            size_t end = i; while (end < list.size() && list[end].rank == list[i].rank && list[end].s->renderOrder == list[i].s->renderOrder) end++;
            for (size_t k = i; k < end; k++) if (!looks[k].late) row.push_back(k); for (size_t k = i; k < end; k++) if (looks[k].late) row.push_back(k); i = end;
        }
        std::vector<ID3D11Predicate*> answers(list.size()); Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
        for (size_t at = 0; at < row.size(); at++) {
            auto& e = list[row[at]]; const Look look = looks[row[at]]; ID3D11Predicate* only = look.late ? answers[row[at]] : nullptr;
            if (look.late && !only) {       // all of them at once, which saves changing everything to and fro
                ctx->RSSetViewports(1, &vp); for (size_t k = at; k < row.size() && looks[row[k]].late && list[row[k]].s->renderOrder == e.s->renderOrder; k++) if (!answers[row[k]]) answers[row[k]] = Ask(*looks[row[k]].known, list[row[k]].box);
                only = answers[row[at]]; Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
            }
            const Surface& m = *e.s; bool invisible = m.stencil == Surface::StencilWriteInvisible || m.depth == Surface::HidesOnly;
            if (!e.it->particles) ctx->PSSetShader(m.shader.empty() ? Clipped(m) ? sliceClipped.Get() : slice.ps.Get() : Custom(m.shader, false, Clipped(m)), nullptr, 0);
            if (!m.shader.empty()) BindProperties(m.shader, m.shaderProperties, true);
            ctx->OMSetBlendState(invisible ? blendNothing.Get() : m.blend == Surface::Transparent ? blendAlpha.Get() : m.blend == Surface::Additive ? blendAdd.Get() : nullptr, nullptr, ~0u);
            ctx->OMSetDepthStencilState(DepthState(m), (UINT)m.stencilValue);
            // "Always on top" squeezes the object into the nearest slice of the depth buffer, so that it still sorts within itself.
            D3D11_VIEWPORT range = vp; if (m.depth == Surface::AlwaysOnTop) range.MaxDepth = 0.05f; ctx->RSSetViewports(1, &range);
            SetObject(*e.it, cam, noWire, {});
            if (e.it->particles) { DrawParticles(*e.it, cam, m); Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ); stats.drawn++; continue; }
            if (only) ctx->SetPredication(only, FALSE);
            drawTets(*e.it, slice);
            if (only) { ctx->SetPredication(nullptr, FALSE); stats.hidden++; } else { stats.drawn++; stats.tetrahedra += (int)e.it->mesh->tets.size() / 4; }
            // At the end of the solid ones: is any of them hidden now? Not for all of them in every picture, as it may be found a little later, and less often for those that are always visible.
            if (e.rank == 1 && (at + 1 == row.size() || list[row[at + 1]].rank != 1 || list[row[at + 1]].s->renderOrder != e.s->renderOrder)) {
                ctx->RSSetViewports(1, &vp); bool asked = false;
                for (size_t k = at + 1; k-- > 0 && list[row[k]].rank == 1 && list[row[k]].s->renderOrder == e.s->renderOrder;) if (auto& l = looks[row[k]]; l.known && !l.late && (picture + row[k]) % (4u << std::min(l.known->seen / 3, 3)) == 0) { Ask(*l.known, list[row[k]].box); asked = true; }
                if (asked) Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
            }
        }
        ctx->RSSetViewports(1, &vp);
    }

    ctx->OMSetBlendState(blendAlpha.Get(), nullptr, ~0u);
    ctx->OMSetDepthStencilState(depthRead.Get(), 0);
    if (opt.grid) {
        Bind(grid, nullptr, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->Draw(3, 0);
    }
    auto drawWire = [&](const DrawItem& it, float mode, float range, float thickness, const Vec4& color) {
        if (!it.mesh || !it.outline) return;            // particles have no outlines
        GpuMesh& g = Upload(*it.mesh, true);
        if (!g.edges) return;
        const float p[4] = { mode, std::max(it.worldRadius * 2, 0.01f), range, thickness };
        SetObject(it, cam, p, color);
        UINT stride = sizeof(Vec4), off = 0;
        ctx->IASetVertexBuffers(0, 1, g.edges.GetAddressOf(), &stride, &off);
        ctx->Draw(g.edgeVerts, 0);
    };
    Bind(wire, edgeLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    if (opt.mode != ViewMode::Slice) {
        for (auto& it : items) {
            if (!it.ghost || !it.mesh || it.mesh->ground) continue;
            drawWire(it, 1, it.worldRadius, opt.wireThickness, { -1, 0, 0, opt.mode == ViewMode::Projection ? 0.95f : 0.8f });
        }
    } else if (opt.ghostOpacity > 0.001f) {
        for (auto& it : items) {
            float dw = std::fabs(cam.ToView(it.world.t).w);
            if (!it.ghost || dw - it.worldRadius > opt.ghostRange || !it.mesh || it.mesh->ground) continue;
            drawWire(it, 0, opt.ghostRange, 1, { -1, 0, 0, opt.ghostOpacity });
        }
    }
    ctx->OMSetDepthStencilState(depthOff.Get(), 0);
    for (auto& it : items) if (std::find(opt.selected.begin(), opt.selected.end(), it.id) != opt.selected.end())
        drawWire(it, opt.mode == ViewMode::Projection ? 1.0f : 0.0f, 1e6f, 1.6f, { 1, 0.62f, 0.1f, 0.85f });

    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ID3D11ShaderResourceView* noTextures[3] = {};
    ctx->PSSetShaderResources(0, 3, noTextures);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ID3D11RenderTargetView* noRtv = nullptr;
    ctx->OMSetRenderTargets(1, &noRtv, nullptr);
    ctx->ResolveSubresource(t.resolved.Get(), 0, t.color.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (opt.effects.empty() || opt.mode == ViewMode::Projection) return;
    if (!t.spare) {
        D3D11_TEXTURE2D_DESC d; t.resolved->GetDesc(&d); dev->CreateTexture2D(&d, nullptr, &t.spare); if (!t.spare) return;
        dev->CreateShaderResourceView(t.spare.Get(), nullptr, &t.spareSrv); dev->CreateRenderTargetView(t.spare.Get(), nullptr, &t.spareRtv);
    }
    ctx->RSSetViewports(1, &vp); ctx->PSSetConstantBuffers(0, 2, cbs); ApplyEffects(t, opt);
    ctx->OMSetRenderTargets(1, &noRtv, nullptr);
}
