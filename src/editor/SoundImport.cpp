#include "SoundImport.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <algorithm>
#include <filesystem>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

static std::string Extension(const std::string& path) { std::string e = std::filesystem::u8path(path).extension().u8string(); for (char& c : e) c = (char)tolower((unsigned char)c); return e; }
bool IsSoundFile(const std::string& path) { const std::string e = Extension(path); for (const char* k : { ".wav", ".mp3", ".m4a", ".aac", ".wma", ".flac" }) if (e == k) return true; return false; }

// Media Foundation is loaded only when it is needed, because some editions of Windows come without it.
static bool Decode(const std::string& path, SoundClip& c, std::string& error) {
    auto fail = [&](const char* m) { error = m; return false; };
    static const HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); if (!plat || !rw) return fail("this Windows cannot read such files. Convert it to WAV first.");
    auto startup = (decltype(&MFStartup))GetProcAddress(plat, "MFStartup"); auto makeType = (decltype(&MFCreateMediaType))GetProcAddress(plat, "MFCreateMediaType"); auto open = (decltype(&MFCreateSourceReaderFromURL))GetProcAddress(rw, "MFCreateSourceReaderFromURL");
    static const bool ready = startup && makeType && open && SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE)); if (!ready) return fail("this Windows cannot read such files. Convert it to WAV first.");
    ComPtr<IMFSourceReader> r; ComPtr<IMFMediaType> want, got; const DWORD audio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM; UINT32 rate = 0, ch = 0, bits = 0;
    if (FAILED(open(std::filesystem::u8path(path).make_preferred().c_str(), nullptr, &r))) return fail("the file is damaged or of an unknown kind");
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE); r->SetStreamSelection(audio, TRUE);
    if (FAILED(makeType(&want)) || FAILED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || FAILED(want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) || FAILED(want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || FAILED(r->SetCurrentMediaType(audio, nullptr, want.Get())) || FAILED(r->GetCurrentMediaType(audio, &got))) return fail("Windows has no decoder for this file");
    if (FAILED(got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) || FAILED(got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch)) || FAILED(got->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits)) || bits != 16 || ch < 1 || ch > 8) return fail("the file has an unknown format");
    const UINT32 out = std::min(ch, 2u); c.rate = (int)rate; c.channels = (int)out; c.data.clear();
    for (;;) {
        DWORD flags = 0; ComPtr<IMFSample> s; if (FAILED(r->ReadSample(audio, 0, nullptr, &flags, nullptr, &s)) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))) return fail("the file is damaged");
        if (s) { ComPtr<IMFMediaBuffer> b; BYTE* p = nullptr; DWORD n = 0; if (FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&p, nullptr, &n))) return fail("the file could not be read");
            auto* v = (const int16_t*)p; for (DWORD f = 0; f < n / 2 / ch; f++) for (UINT32 q = 0; q < out; q++) c.data.push_back(v[f * ch + q]); b->Unlock(); }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break; if (c.data.size() > (size_t)600 * 1000 * 1000) return fail("the file is too long");
    }
    return c.data.empty() ? fail("the file contains no sound") : true;
}
bool ReadSoundFile(const std::string& path, SoundClip& c, std::string& error) {
    if (Extension(path) != ".wav") return Decode(path, c, error); std::string bytes; if (!ReadTextFile(path, bytes)) { error = "it could not be opened"; return false; } return Sounds::ReadWav(bytes, c, error) || (error.find("not supported") != std::string::npos && Decode(path, c, error));
}
