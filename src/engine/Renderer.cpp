#include "Renderer.h"
#include "Assets.h"
#include "Glsl.h"
#include "Image.h"
#include "Log.h"
#include "Shaders.h"
#include <cstring>
#include <d3dcompiler.h>
#include <filesystem>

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

Renderer::GpuMesh& Renderer::Upload(const Mesh4D& m) {
    auto it = meshes.find(&m);
    if (it != meshes.end() && it->second.version == m.version) { it->second.used = 0; return it->second; }
    if (it != meshes.end() && m.version && m.rest && it->second.version && it->second.rest == m.rest && it->second.indexCount == m.tets.size() && it->second.edgeVerts == m.edges.size()) {      // the same model in another pose
        auto put = [&](ID3D11Buffer* b, const void* data, size_t bytes) { D3D11_BUFFER_DESC d; if (!b) return bytes == 0; b->GetDesc(&d); D3D11_MAPPED_SUBRESOURCE s; if (d.ByteWidth != bytes || FAILED(ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &s))) return false; memcpy(s.pData, data, bytes); ctx->Unmap(b, 0); return true; };
        if (put(it->second.vb.Get(), m.verts.data(), m.verts.size() * sizeof(Vertex4)) && put(it->second.edges.Get(), m.edges.data(), m.edges.size() * sizeof(Vec4))) { it->second.version = m.version; it->second.used = 0; return it->second; }
    }
    GpuMesh g; g.version = m.version; g.rest = m.rest;
    auto make = [&](const void* data, size_t bytes, UINT bind, ComPtr<ID3D11Buffer>& out) {
        if (!bytes) return;
        D3D11_BUFFER_DESC d{ (UINT)bytes, D3D11_USAGE_IMMUTABLE, bind }; if (m.version && bind == D3D11_BIND_VERTEX_BUFFER) { d.Usage = D3D11_USAGE_DYNAMIC; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; }
        D3D11_SUBRESOURCE_DATA s{ data };
        dev->CreateBuffer(&d, &s, &out);
    };
    make(m.verts.data(), m.verts.size() * sizeof(Vertex4), D3D11_BIND_VERTEX_BUFFER, g.vb);
    make(m.tets.data(), m.tets.size() * 4, D3D11_BIND_INDEX_BUFFER, g.ib);
    make(m.edges.data(), m.edges.size() * sizeof(Vec4), D3D11_BIND_VERTEX_BUFFER, g.edges);
    g.indexCount = (UINT)m.tets.size(); g.edgeVerts = (UINT)m.edges.size();
    return meshes[&m] = g;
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

    auto drawTets = [&](const DrawItem& it) {
        GpuMesh& g = Upload(*it.mesh);
        UINT stride = sizeof(Vertex4), off = 0;
        ctx->IASetVertexBuffers(0, 1, g.vb.GetAddressOf(), &stride, &off);
        ctx->IASetIndexBuffer(g.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        ctx->DrawIndexed(g.indexCount, 0, 0);
    };
    auto inSlice = [&](const DrawItem& it) { return RenderData::InSlice(it, cam); };

    if (useShadow && !opt.keepShadows) {
        ctx->OMSetRenderTargets(0, nullptr, shadowDsv.Get());
        ctx->ClearDepthStencilView(shadowDsv.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        D3D11_VIEWPORT vp{ 0, 0, (float)kShadowSize, (float)kShadowSize, 0, 1 };
        ctx->RSSetViewports(1, &vp); ctx->RSSetState(rasterShadow.Get());
        ctx->OMSetDepthStencilState(depthOn.Get(), 0);
        Bind(shadow, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
        for (auto& it : items) if (RenderData::CastsShadow(it, cam)) { SetObject(it, cam, noWire, {}); drawTets(it); }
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
            list.push_back(RenderData::MakeEntry(it, Visible(it), cam));
        }
        RenderData::Order(list);
        Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ);
        for (auto& e : list) {
            const Surface& m = *e.s; bool invisible = m.stencil == Surface::StencilWriteInvisible || m.depth == Surface::HidesOnly;
            if (!e.it->particles) ctx->PSSetShader(m.shader.empty() ? Clipped(m) ? sliceClipped.Get() : slice.ps.Get() : Custom(m.shader, false, Clipped(m)), nullptr, 0);
            if (!m.shader.empty()) BindProperties(m.shader, m.shaderProperties, true);
            ctx->OMSetBlendState(invisible ? blendNothing.Get() : m.blend == Surface::Transparent ? blendAlpha.Get() : m.blend == Surface::Additive ? blendAdd.Get() : nullptr, nullptr, ~0u);
            ctx->OMSetDepthStencilState(DepthState(m), (UINT)m.stencilValue);
            // "Always on top" squeezes the object into the nearest slice of the depth buffer, so that it still sorts within itself.
            D3D11_VIEWPORT range = vp; if (m.depth == Surface::AlwaysOnTop) range.MaxDepth = 0.05f; ctx->RSSetViewports(1, &range);
            SetObject(*e.it, cam, noWire, {});
            if (e.it->particles) { DrawParticles(*e.it, cam, m); Bind(slice, meshLayout.Get(), D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ); stats.drawn++; continue; }
            drawTets(*e.it);
            stats.drawn++; stats.tetrahedra += (int)e.it->mesh->tets.size() / 4;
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
        GpuMesh& g = Upload(*it.mesh);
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
            if (!it.ghost || !it.mesh || it.mesh->name == "Terrain") continue;
            drawWire(it, 1, it.worldRadius, opt.wireThickness, { -1, 0, 0, opt.mode == ViewMode::Projection ? 0.95f : 0.8f });
        }
    } else if (opt.ghostOpacity > 0.001f) {
        for (auto& it : items) {
            float dw = std::fabs(cam.ToView(it.world.t).w);
            if (!it.ghost || dw - it.worldRadius > opt.ghostRange || !it.mesh || it.mesh->name == "Terrain") continue;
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
