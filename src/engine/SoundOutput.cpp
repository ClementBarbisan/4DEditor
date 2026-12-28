// Brings the mixer's sound to the loudspeakers: WASAPI on Windows, Web Audio in browsers, AAudio on the Quest.
#include "Sound.h"
#include "Log.h"
#include <algorithm>
#include <atomic>
#include <chrono>

static std::vector<float>* s_record = nullptr; static double s_owed = 0;
void Audio::Record(std::vector<float>* to) { s_record = to; }
static void Advance(float dt) {                 // nobody listens: only time passes
    s_owed += std::min(dt, 0.5f) * (double)Sounds::kRate; const int n = (int)s_owed; s_owed -= n; std::vector<float> b((size_t)n * 2); Audio::Mix(b.data(), n); if (s_record) s_record->insert(s_record->end(), b.begin(), b.end());
}

#if defined(_WIN32)
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <thread>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

static std::thread s_thread; static std::atomic<bool> s_quit{ false }, s_running{ false };
static std::wstring DefaultDevice(IMMDeviceEnumerator* e, ComPtr<IMMDevice>& d) { d.Reset(); std::wstring r; LPWSTR id = nullptr; if (SUCCEEDED(e->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) { r = id; CoTaskMemFree(id); } return r; }
static void PlayOn(IMMDeviceEnumerator* e) {    // until the device is gone or another one becomes the standard
    ComPtr<IMMDevice> device; const std::wstring name = DefaultDevice(e, device); ComPtr<IAudioClient> client; ComPtr<IAudioRenderClient> out; UINT32 size = 0; if (name.empty() || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client))) return;
    WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; f.nChannels = 2; f.nSamplesPerSec = Sounds::kRate; f.wBitsPerSample = 32; f.nBlockAlign = 8; f.nAvgBytesPerSec = f.nSamplesPerSec * 8;
    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 300000, 0, &f, nullptr))) return;       // 30 ms
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr); struct Close { HANDLE h; ~Close() { CloseHandle(h); } } close{ event };
    if (FAILED(client->SetEventHandle(event)) || FAILED(client->GetBufferSize(&size)) || FAILED(client->GetService(IID_PPV_ARGS(&out))) || FAILED(client->Start())) return;
    auto checked = std::chrono::steady_clock::now(); s_running = true;
    while (!s_quit) {
        WaitForSingleObject(event, 200); UINT32 used = 0; BYTE* b = nullptr; if (FAILED(client->GetCurrentPadding(&used))) break;
        if (size > used) { if (FAILED(out->GetBuffer(size - used, &b))) break; Audio::Mix((float*)b, (int)(size - used)); if (FAILED(out->ReleaseBuffer(size - used, 0))) break; }
        if (auto now = std::chrono::steady_clock::now(); now - checked > std::chrono::seconds(1)) { checked = now; ComPtr<IMMDevice> d; if (DefaultDevice(e, d) != name) break; }
    }
    s_running = false; client->Stop();
}
void Audio::Open() {
    if (s_thread.joinable()) return; s_quit = false;
    s_thread = std::thread([] {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return; SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        { ComPtr<IMMDeviceEnumerator> e; if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e)))) while (!s_quit) { PlayOn(e.Get()); for (int i = 0; i < 10 && !s_quit; i++) Sleep(50); } }
        CoUninitialize();
    });
}
void Audio::Close() { s_quit = true; if (s_thread.joinable()) s_thread.join(); }
void Audio::Tick(float dt) { if (!s_running) Advance(dt); }
const char* Audio::OutputState() { return s_running ? "playing" : s_thread.joinable() ? "no device" : "off"; }

#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
// Browsers allow sound only after the player clicked or pressed a key; the ones that do not mind wait for the start of the game too (held). Every frame fills up what is planned ahead.
EM_JS(int, SoundOpen, (int rate), {
    var C = window.AudioContext || window.webkitAudioContext; if (!C) return 0; var c; try { c = new C({ sampleRate: rate, latencyHint: "interactive" }); } catch (e) { try { c = new C(); } catch (e2) { return 0; } }
    var gain = c.createGain(); gain.connect(c.destination); window.gameAudio = { context: c, output: gain, next: 0, late: 0, held: true };
    var wake = function() { if (c.state != "running" && c.state != "closed") c.resume().catch(function() {}); }; ["pointerdown", "mousedown", "touchend", "keydown"].forEach(function(n) { window.addEventListener(n, wake, true); }); return 1;
});
EM_JS(int, SoundWanted, (int rate), {
    var a = window.gameAudio; if (!a || a.held || a.context.state != "running") return -1; var now = a.context.currentTime, ahead = a.next - now; if (ahead < 0.005) { if (a.next) a.late++; a.next = now + 0.03; ahead = 0.03; }
    return Math.max(0, Math.round((0.1 - ahead) * rate));
});
EM_JS(void, SoundPush, (const float* data, int frames, int rate), {
    var a = window.gameAudio, b = a.context.createBuffer(2, frames, rate), at = data >> 2; for (var q = 0; q < 2; q++) { var d = b.getChannelData(q); for (var i = 0; i < frames; i++) d[i] = HEAPF32[at + i * 2 + q]; }
    var s = a.context.createBufferSource(); s.buffer = b; s.connect(a.output); s.start(a.next); a.next += frames / rate;
});
static bool s_open = false, s_begun = false;
void Audio::Open() { if (!s_open) s_open = SoundOpen(Sounds::kRate); }
void Audio::Close() {}
void Audio::Tick(float dt) {
    const int n = s_open ? SoundWanted(Sounds::kRate) : -1; if (n < 0) { if (!s_open || s_begun) Advance(dt); return; }      // before the first click everything waits, so that nothing is missed
    s_begun = true; if (!n) return; static std::vector<float> b; b.resize((size_t)n * 2); Mix(b.data(), n); SoundPush(b.data(), n, Sounds::kRate);
}
const char* Audio::OutputState() { return !s_open ? "off" : s_begun ? "playing" : "waiting for a click"; }

#elif defined(__ANDROID__)
#include <aaudio/AAudio.h>
static AAudioStream* s_stream = nullptr; static std::atomic<bool> s_lost{ false }; static bool s_wanted = false; static std::chrono::steady_clock::time_point s_tried;
static void Release() { if (s_stream) { AAudioStream_requestStop(s_stream); AAudioStream_close(s_stream); s_stream = nullptr; } }
static void Connect() {
    s_tried = std::chrono::steady_clock::now(); AAudioStreamBuilder* b = nullptr; if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return; s_lost = false;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setSampleRate(b, Sounds::kRate); AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY); AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setDataCallback(b, [](AAudioStream*, void*, void* data, int32_t frames) -> aaudio_data_callback_result_t { Audio::Mix((float*)data, frames); return AAUDIO_CALLBACK_RESULT_CONTINUE; }, nullptr);
    AAudioStreamBuilder_setErrorCallback(b, [](AAudioStream*, void*, aaudio_result_t) { s_lost = true; }, nullptr);       // for example when headphones are plugged in; it may not be closed here
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s_stream); AAudioStreamBuilder_delete(b); if (r == AAUDIO_OK) { AAudioStream_setBufferSizeInFrames(s_stream, AAudioStream_getFramesPerBurst(s_stream) * 3); r = AAudioStream_requestStart(s_stream); } else s_stream = nullptr;
    if (r != AAUDIO_OK) { LOG_WARN("Sound could not start: %s", AAudio_convertResultToText(r)); Release(); }
}
void Audio::Open() { if (!s_wanted) { s_wanted = true; Connect(); } }
void Audio::Close() { s_wanted = false; Release(); }
void Audio::Tick(float dt) { if (s_wanted && (s_lost || !s_stream) && std::chrono::steady_clock::now() - s_tried > std::chrono::seconds(1)) { Release(); Connect(); } if (!s_stream) Advance(dt); }
const char* Audio::OutputState() { return s_stream ? "playing" : "off"; }
#else
void Audio::Open() {} void Audio::Close() {} void Audio::Tick(float dt) { Advance(dt); } const char* Audio::OutputState() { return "off"; }
#endif
