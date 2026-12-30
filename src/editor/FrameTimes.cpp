#include "FrameTimes.h"
#include <algorithm>
#include <chrono>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
namespace FrameTimes {
namespace {
// The graphics card answers a few frames later, so several frames of questions are on their way.
struct Asked { static const int kSpans = 8; ComPtr<ID3D11Query> clock, start, end, from[kSpans], to[kSpans]; int spans = 0; bool waiting = false; };
Asked asked[6]; int current = -1, next = 0; bool open = false; ID3D11DeviceContext* ctx = nullptr;
long long frameStart = 0, sumStart = 0; double cpu = 0, slowest = 0, part[Parts] = {}, gpu = 0, gpuGame = 0; int frames = 0, answers = 0; Times last;
long long Now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool Make(ID3D11Device* d, Asked& a) {
    if (a.clock) return true; auto make = [&](ComPtr<ID3D11Query>& q, D3D11_QUERY t) { D3D11_QUERY_DESC k = { t, 0 }; return SUCCEEDED(d->CreateQuery(&k, &q)); };
    bool ok = make(a.start, D3D11_QUERY_TIMESTAMP) && make(a.end, D3D11_QUERY_TIMESTAMP); for (int i = 0; i < Asked::kSpans && ok; i++) ok = make(a.from[i], D3D11_QUERY_TIMESTAMP) && make(a.to[i], D3D11_QUERY_TIMESTAMP);
    return ok && make(a.clock, D3D11_QUERY_TIMESTAMP_DISJOINT);
}
// Reads an answer if it is there; never waits.
void Collect(Asked& a) {
    auto get = [&](ID3D11Query* q, void* to, UINT size) { return ctx->GetData(q, to, size, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK; };
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT c; UINT64 s, e, game = 0; if (!get(a.clock.Get(), &c, sizeof c) || !get(a.start.Get(), &s, sizeof s) || !get(a.end.Get(), &e, sizeof e)) return;
    for (int i = 0; i < a.spans; i++) { UINT64 x, y; if (!get(a.from[i].Get(), &x, sizeof x) || !get(a.to[i].Get(), &y, sizeof y)) return; if (y > x) game += y - x; }
    a.waiting = false; if (c.Disjoint || !c.Frequency || e < s) return;        // its clock changed speed meanwhile
    gpu += (e - s) * 1000.0 / c.Frequency; gpuGame += game * 1000.0 / c.Frequency; answers++;
}
}
const Times& Last() { return last; }

void Begin(ID3D11Device* device, ID3D11DeviceContext* context) {
    ctx = context; const long long now = Now(); if (frameStart) { frames++; slowest = std::max(slowest, (now - frameStart) / 1e6); } else sumStart = now; frameStart = now;
    for (auto& a : asked) if (a.waiting) Collect(a);
    if (now - sumStart > 500000000 && frames) {
        last.frame = float((now - sumStart) / 1e6 / frames); last.slowest = (float)slowest; last.cpu = float(cpu / frames); for (int i = 0; i < Parts; i++) { last.part[i] = float(part[i] / frames); part[i] = 0; } last.known = true;
        if (answers) { last.gpu = float(gpu / answers); last.gpuGame = float(gpuGame / answers); } last.gpuKnown = answers > 0; sumStart = now; frames = answers = 0; cpu = slowest = gpu = gpuGame = 0;
    }
    Asked& a = asked[next]; current = -1; if (!a.waiting && Make(device, a)) { current = next; next = (next + 1) % 6; a.spans = 0; open = true; ctx->Begin(a.clock.Get()); ctx->End(a.start.Get()); }
}
void End() {
    cpu += (Now() - frameStart) / 1e6; if (current < 0) return; Asked& a = asked[current]; ctx->End(a.end.Get()); ctx->End(a.clock.Get()); a.waiting = true; open = false;
}
void Release() { for (auto& a : asked) a = {}; current = -1; open = false; ctx = nullptr; }

Measure::Measure(Part p) : part(p), start(Now()) {}
Measure::~Measure() { FrameTimes::part[part] += (Now() - start) / 1e6; }
MeasureGame::MeasureGame() : at(-1) { if (current >= 0 && open && asked[current].spans < Asked::kSpans) { at = asked[current].spans++; ctx->End(asked[current].from[at].Get()); } }
MeasureGame::~MeasureGame() { if (at >= 0) ctx->End(asked[current].to[at].Get()); }
}
