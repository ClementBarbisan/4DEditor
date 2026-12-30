#include "Platform.h"
#include "../engine/Image.h"
#include <windows.h>
#include <d3d11.h>
#include <filesystem>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

static HWND s_hwnd;
static std::wstring W(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }
static std::string U(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s; }
static std::wstring Native(const std::string& s) { return std::filesystem::path(W(s)).make_preferred().wstring(); }

void Platform::SetWindow(void* h) { s_hwnd = (HWND)h; }
std::string Platform::ExePath() { std::wstring b(32768, 0); b.resize(GetModuleFileNameW(nullptr, b.data(), (DWORD)b.size())); return U(b); }

static std::string Dialog(REFCLSID id, const std::string& dir, const std::string& name, bool folder, int kind = 0) {
    ComPtr<IFileDialog> d;
    if (FAILED(CoCreateInstance(id, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d)))) return "";
    if (folder) { FILEOPENDIALOGOPTIONS o; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS); }
    else if (kind) { COMDLG_FILTERSPEC f{ kind == 3 ? L"Sounds" : kind == 2 ? L"3D models" : L"Images", kind == 3 ? L"*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac" : kind == 2 ? L"*.fbx;*.glb;*.gltf;*.obj;*.stl" : L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff" }; d->SetFileTypes(1, &f); }
    else { COMDLG_FILTERSPEC f{ L"4DSpace scene", L"*.scene4d" }; d->SetFileTypes(1, &f); d->SetDefaultExtension(L"scene4d"); }
    ComPtr<IShellItem> start;
    if (!dir.empty() && SUCCEEDED(SHCreateItemFromParsingName(Native(dir).c_str(), nullptr, IID_PPV_ARGS(&start)))) d->SetFolder(start.Get());
    if (!name.empty()) d->SetFileName(W(name).c_str());
    ComPtr<IShellItem> r; PWSTR p = nullptr;
    if (FAILED(d->Show(s_hwnd)) || FAILED(d->GetResult(&r)) || FAILED(r->GetDisplayName(SIGDN_FILESYSPATH, &p))) return "";
    std::string s = U(p); CoTaskMemFree(p); return s;
}
std::string Platform::OpenFile(const std::string& dir) { return Dialog(CLSID_FileOpenDialog, dir, "", false); }
std::string Platform::OpenImage() { return Dialog(CLSID_FileOpenDialog, "", "", false, 1); }
std::string Platform::OpenModel() { return Dialog(CLSID_FileOpenDialog, "", "", false, 2); }
std::string Platform::OpenSound() { return Dialog(CLSID_FileOpenDialog, "", "", false, 3); }
std::string Platform::SaveFile(const std::string& dir, const std::string& name) { return Dialog(CLSID_FileSaveDialog, dir, name, false); }
std::string Platform::PickFolder(const std::string& start) { return Dialog(CLSID_FileOpenDialog, start, "", true); }
void Platform::Reveal(const std::string& f) { ShellExecuteW(s_hwnd, L"explore", Native(f).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
bool Platform::Recycle(const std::string& f, std::string& error) {
    std::wstring from = Native(f); from.push_back(0); SHFILEOPSTRUCTW op{}; op.hwnd = s_hwnd; op.wFunc = FO_DELETE; op.pFrom = from.c_str(); op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT | FOF_NOERRORUI;      // Windows asks when it could only delete it for good
    const int r = SHFileOperationW(&op); if (r || op.fAnyOperationsAborted) { error = r ? "Windows could not move it to the recycle bin. It may be open in another program." : "Nothing was deleted."; return false; } return true;
}
void Platform::Launch(const std::string& e) { auto p = Native(e); ShellExecuteW(s_hwnd, L"open", p.c_str(), nullptr, std::filesystem::path(p).parent_path().c_str(), SW_SHOWNORMAL); }

std::string Platform::Documents() { PWSTR p = nullptr; std::string r; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) r = std::filesystem::path(p).generic_u8string(); CoTaskMemFree(p); return r; }
bool Platform::StartEditor(const std::string& project, const std::string& scene) {
    std::wstring line = L"\"" + W(ExePath()) + L"\" --project \"" + W(project) + L"\"" + (scene.empty() ? L"" : L" \"" + W(scene) + L"\""); STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(W(ExePath()).c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false; CloseHandle(pi.hProcess); CloseHandle(pi.hThread); return true;
}

int Platform::RunTool(const std::string& line, std::string& output) {
    int n = MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, w.data(), n); output.clear();
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE }; HANDLE r = nullptr, o = nullptr; if (!CreatePipe(&r, &o, &sa, 0)) return -1; SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    HANDLE none = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr); STARTUPINFOW si{ sizeof si }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = o; si.hStdInput = none; PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, w.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi); CloseHandle(o); if (none != INVALID_HANDLE_VALUE) CloseHandle(none); if (!ok) { CloseHandle(r); output = "could not start " + line; return -1; }
    char b[4096]; DWORD got; while (ReadFile(r, b, sizeof b, &got, nullptr) && got) output.append(b, got); WaitForSingleObject(pi.hProcess, INFINITE); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(r); return (int)code;
}

bool Platform::SavePng(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex, const std::string& path) {
    D3D11_TEXTURE2D_DESC d; tex->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> s; if (FAILED(dev->CreateTexture2D(&d, nullptr, &s))) return false;
    ctx->CopyResource(s.Get(), tex);
    D3D11_MAPPED_SUBRESOURCE m; if (FAILED(ctx->Map(s.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    Image im; im.width = (int)d.Width; im.height = (int)d.Height; im.rgba.resize((size_t)d.Width * d.Height * 4);
    for (UINT y = 0; y < d.Height; y++) for (UINT x = 0; x < d.Width; x++) { uint8_t* o = &im.rgba[((size_t)y * d.Width + x) * 4]; const uint8_t* p = (uint8_t*)m.pData + y * m.RowPitch + x * 4; for (int c = 0; c < 3; c++) o[c] = p[c]; o[3] = 255; }
    ctx->Unmap(s.Get(), 0);
    return SavePngFile(path, im);
}
