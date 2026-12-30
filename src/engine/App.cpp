#include "App.h"
#include "Log.h"
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
EM_JS(int, PageFull, (), { return document.fullscreenElement ? 1 : 0; });
EM_JS(void, PageSetFull, (int on), {      // browsers allow it only shortly after a click or a key
    try { var p = on ? document.fullscreenElement ? null : document.documentElement.requestFullscreen() : document.fullscreenElement ? document.exitFullscreen() : null; if (p && p.catch) p.catch(function() {}); } catch (e) {}
});
#endif

static bool s_quit = false; [[maybe_unused]] static bool s_window = false, s_full = false, s_wantFull = false, s_ask = false; static int s_w = 0, s_h = 0, s_wantW = 0, s_wantH = 0;

void App::Quit() { s_quit = true; }
bool App::IsQuitting() { return s_quit; }
void App::Reset() { s_quit = s_ask = false; s_wantW = s_wantH = 0; }
void App::Size(int& w, int& h) { w = s_w; h = s_h; }
#ifdef __EMSCRIPTEN__
bool App::HasWindow() { return true; }
bool App::IsFullscreen() { return PageFull() != 0; }
void App::SetFullscreen(bool on) { PageSetFull(on); }
void App::SetWindow(int, int) {}
void App::Tick(void*) {}
#else
bool App::HasWindow() { return s_window; }
bool App::IsFullscreen() { return s_ask ? s_wantFull : s_full; }
void App::SetFullscreen(bool on) { if (!s_window) { LOG_INFO("Only a built game has a window that can fill the screen."); return; } s_ask = true; s_wantFull = on; if (on) s_wantW = s_wantH = 0; }
void App::SetWindow(int w, int h) { if (!s_window) { LOG_INFO("Only a built game has a window with a size of its own."); return; } s_ask = true; s_wantFull = false; s_wantW = std::clamp(w, 320, 7680); s_wantH = std::clamp(h, 240, 4320); }
void App::Tick(void* handle) {
#ifdef _WIN32
    HWND hwnd = (HWND)handle; static WINDOWPLACEMENT before{}; const DWORD normal = WS_OVERLAPPEDWINDOW, shown = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE; s_window = true; s_full = ((DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION;
    if (s_ask) {
        s_ask = false; MONITORINFO m{ sizeof m }; GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &m);
        if (s_wantFull && !s_full) {
            before.length = sizeof before; GetWindowPlacement(hwnd, &before); SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | shown);
            SetWindowPos(hwnd, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOACTIVATE);
        } else if (!s_wantFull && (s_full || s_wantW)) {
            const int areaW = m.rcWork.right - m.rcWork.left, areaH = m.rcWork.bottom - m.rcWork.top; const bool known = before.length && !s_wantW; if (shown && !s_full && IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE); SetWindowLongPtrW(hwnd, GWL_STYLE, normal | shown);
            if (known) { if (!shown) before.showCmd = SW_HIDE; SetWindowPlacement(hwnd, &before); SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }
            else {              // in the middle of the screen, and no larger than it
                RECT r{ 0, 0, s_wantW ? s_wantW : areaW * 3 / 4, s_wantH ? s_wantH : areaH * 3 / 4 }; AdjustWindowRect(&r, normal, FALSE); const int w = std::min((int)(r.right - r.left), areaW), h = std::min((int)(r.bottom - r.top), areaH);
                SetWindowPos(hwnd, nullptr, m.rcWork.left + (areaW - w) / 2, m.rcWork.top + (areaH - h) / 2, w, h, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        s_wantW = s_wantH = 0; s_full = s_wantFull;
    }
    RECT c; if (GetClientRect(hwnd, &c) && c.right > 0) { s_w = c.right; s_h = c.bottom; }
#else
    (void)handle;
#endif
}
#endif
