#include "Image.h"
#include <algorithm>
#include <filesystem>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

static ComPtr<IWICImagingFactory> Factory() { ComPtr<IWICImagingFactory> f; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)); return f; }
static std::wstring Native(const std::string& p) { return std::filesystem::u8path(p).make_preferred().wstring(); }

bool LoadImageFile(const std::string& path, Image& out, int maxSize) {
    auto f = Factory(); ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICFormatConverter> c; ComPtr<IWICBitmapScaler> s; UINT w = 0, h = 0;
    if (!f || FAILED(f->CreateDecoderFromFilename(Native(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h) return false;
    IWICBitmapSource* src = frame.Get();
    if (w > (UINT)maxSize || h > (UINT)maxSize) {
        double k = (double)maxSize / std::max(w, h); w = std::max(1u, (UINT)(w * k)); h = std::max(1u, (UINT)(h * k));
        if (FAILED(f->CreateBitmapScaler(&s)) || FAILED(s->Initialize(src, w, h, WICBitmapInterpolationModeFant))) return false;
        src = s.Get();
    }
    if (FAILED(f->CreateFormatConverter(&c)) || FAILED(c->Initialize(src, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    Image r; r.width = (int)w; r.height = (int)h; r.rgba.resize((size_t)w * h * 4);
    if (FAILED(c->CopyPixels(nullptr, w * 4, (UINT)r.rgba.size(), r.rgba.data()))) return false;
    out = std::move(r); return true;
}

bool SavePngFile(const std::string& path, const Image& im) {
    if (im.width <= 0 || im.height <= 0 || im.rgba.size() != (size_t)im.width * im.height * 4) return false;
    std::vector<uint8_t> bgra(im.rgba); for (size_t i = 0; i < bgra.size(); i += 4) std::swap(bgra[i], bgra[i + 2]);
    auto f = Factory(); ComPtr<IWICStream> st; ComPtr<IWICBitmapEncoder> e; ComPtr<IWICBitmapFrameEncode> fr; WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    return f && SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(Native(path).c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
        SUCCEEDED(e->Initialize(st.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
        SUCCEEDED(fr->SetSize(im.width, im.height)) && SUCCEEDED(fr->SetPixelFormat(&fmt)) && fmt == GUID_WICPixelFormat32bppBGRA &&
        SUCCEEDED(fr->WritePixels(im.height, im.width * 4, (UINT)bgra.size(), bgra.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
}
