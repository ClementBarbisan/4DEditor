#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#else
#include <emscripten.h>
#endif
#include "NetLink.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <thread>

bool NetLinks::SplitAddress(const std::string& in, std::string& host, int& port) {
    std::string s = in; s.erase(0, std::min(s.find_first_not_of(" \t"), s.size())); s.erase(s.find_last_not_of(" \t") + 1);
    for (auto* p : { "ws://", "http://" }) if (!s.compare(0, strlen(p), p)) s.erase(0, strlen(p));
    while (!s.empty() && s.back() == '/') s.pop_back();
    std::string number; const size_t colon = s.rfind(':');
    if (!s.empty() && s[0] == '[') { const size_t e = s.find(']'); if (e == std::string::npos) return false; host = s.substr(1, e - 1); if (e + 1 < s.size()) { if (s[e + 1] != ':') return false; number = s.substr(e + 2); if (number.empty()) return false; } }
    else if (colon != std::string::npos && s.find(':') == colon) { host = s.substr(0, colon); number = s.substr(colon + 1); if (number.empty()) return false; }
    else host = s;
    if (host.empty() || host.size() > 253) return false;
    for (char c : host) if (!isalnum((unsigned char)c) && !strchr(".-_:%", c)) return false;
    if (!number.empty()) { if (number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos) return false; port = atoi(number.c_str()); }
    return port > 0 && port < 65536;
}

// ---------------------------------------------------------------- within one program

namespace {
struct Queue { std::deque<std::pair<double, std::string>> items; bool closed = false; double closedAt = 0; };
struct MemoryLink : NetLink {
    std::shared_ptr<NetLinks::Wire> wire; std::shared_ptr<Queue> in, out; bool closed = false;
    ~MemoryLink() override { Close(); }
    State Poll() override { return closed || (in->closed && in->closedAt <= wire->now && in->items.empty()) ? Closed : Open; }
    void Send(const std::string& m) override { if (!closed) out->items.push_back({ wire->now + wire->delay, m }); }
    bool Receive(std::string& m) override { if (in->items.empty() || in->items.front().first > wire->now) return false; m = std::move(in->items.front().second); in->items.pop_front(); return true; }
    void Close() override { if (closed) return; closed = true; out->closed = true; out->closedAt = wire->now + wire->delay; }
};
}
void NetLinks::Pair(const std::shared_ptr<Wire>& wire, std::unique_ptr<NetLink>& a, std::unique_ptr<NetLink>& b) {
    auto x = std::make_unique<MemoryLink>(), y = std::make_unique<MemoryLink>(); x->wire = y->wire = wire;
    x->in = y->out = std::make_shared<Queue>(); x->out = y->in = std::make_shared<Queue>(); a = std::move(x); b = std::move(y);
}

// ---------------------------------------------------------------- the greeting of WebSocket: SHA-1 and Base64

static std::string Base64(const uint8_t* d, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string r;
    for (size_t i = 0; i < n; i += 3) { const uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0); r += t[v >> 18]; r += t[v >> 12 & 63]; r += i + 1 < n ? t[v >> 6 & 63] : '='; r += i + 2 < n ? t[v & 63] : '='; }
    return r;
}
std::string NetLinks::AcceptKey(const std::string& key) {
    std::string m = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"; const uint64_t bits = m.size() * 8; m += (char)0x80; while (m.size() % 64 != 56) m += '\0'; for (int i = 7; i >= 0; i--) m += (char)(bits >> (i * 8));
    uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }; auto rol = [](uint32_t x, int n) { return x << n | x >> (32 - n); };
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[80]; for (int i = 0; i < 16; i++) { w[i] = 0; for (int k = 0; k < 4; k++) w[i] = w[i] << 8 | (uint8_t)m[at + i * 4 + k]; } for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d, k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const uint32_t t = rol(a, 5) + f + e + k + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    uint8_t out[20]; for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - i % 4 * 8)); return Base64(out, 20);
}

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- in a browser

EM_JS(int, WsOpen, (const char* url), {
    var all = Module.netLinks = Module.netLinks || []; var s = { queue: [], state: 0 };
    try { s.ws = new WebSocket(UTF8ToString(url)); } catch (e) { return -1; }
    s.ws.binaryType = "arraybuffer"; s.ws.onopen = function() { s.state = 1; }; s.ws.onclose = s.ws.onerror = function() { s.state = 2; };
    s.ws.onmessage = function(e) { if (e.data instanceof ArrayBuffer) s.queue.push(new Uint8Array(e.data)); }; all.push(s); return all.length - 1;
});
EM_JS(int, WsState, (int i), { return Module.netLinks[i].state; });
EM_JS(void, WsSend, (int i, const char* data, int size), { var s = Module.netLinks[i]; if (s.state == 1) s.ws.send(HEAPU8.slice(data, data + size)); });
EM_JS(int, WsNext, (int i), { var q = Module.netLinks[i].queue; return q.length ? q[0].length : -1; });
EM_JS(void, WsRead, (int i, char* to), { HEAPU8.set(Module.netLinks[i].queue.shift(), to); });
EM_JS(void, WsClose, (int i), { var s = Module.netLinks[i]; s.state = 2; try { s.ws.close(); } catch (e) {} });
namespace {
struct BrowserLink : NetLink {
    int id = -1; bool was = false;
    ~BrowserLink() override { Close(); }
    State Poll() override { const int s = id < 0 ? 2 : WsState(id); if (s == 1) was = true; if (s == 2 && error.empty()) error = was ? "the connection was lost" : "nobody answered at that address, or this page may not connect to it"; return s == 0 ? Connecting : s == 1 ? Open : Closed; }
    void Send(const std::string& m) override { if (id >= 0) WsSend(id, m.data(), (int)m.size()); }
    bool Receive(std::string& m) override { const int n = id < 0 ? -1 : WsNext(id); if (n < 0) return false; m.resize(n); WsRead(id, &m[0]); return true; }
    void Close() override { if (id >= 0) WsClose(id); }
};
}
bool NetLinks::CanListen() { return false; }
std::unique_ptr<NetListener> NetLinks::Listen(int, bool, std::string& error) { error = "a game in a browser can join, but not host"; return nullptr; }
std::unique_ptr<NetLink> NetLinks::Connect(const std::string& host, int port) { auto l = std::make_unique<BrowserLink>(); l->id = WsOpen(("ws://" + (host.find(':') != std::string::npos ? "[" + host + "]" : host) + ":" + std::to_string(port) + "/").c_str()); return l; }
std::vector<std::string> NetLinks::Addresses() { return {}; }

#else
// ---------------------------------------------------------------- sockets

#ifdef _WIN32
using Socket = SOCKET; constexpr Socket kNone = INVALID_SOCKET;
static void Shut(Socket s) { closesocket(s); }
static bool Waiting() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAEALREADY; }
static void Begin() { static const bool once = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }(); (void)once; }
static void NoWait(Socket s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
constexpr int kFlags = 0;
#else
using Socket = int; constexpr Socket kNone = -1;
static void Shut(Socket s) { close(s); }
static bool Waiting() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS || errno == EINTR; }
static void Begin() {}
static void NoWait(Socket s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
constexpr int kFlags = MSG_NOSIGNAL;
#endif
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static std::string Lower(std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }
static std::string Header(const std::string& head, const char* name) {      // names of headers are not case sensitive
    const std::string low = Lower(head), want = std::string("\r\n") + name + ":"; const size_t p = low.find(want); if (p == std::string::npos) return "";
    size_t a = p + want.size(), e = head.find("\r\n", a); std::string v = head.substr(a, e - a); v.erase(0, std::min(v.find_first_not_of(" \t"), v.size())); v.erase(v.find_last_not_of(" \t") + 1); return v;
}

namespace {
struct Lookup { std::atomic<bool> done{ false }; std::vector<std::pair<sockaddr_storage, int>> found; };     // names are looked up in the background, that can take seconds
struct SocketLink : NetLink {
    enum Phase { Resolving, Dialing, Greeting, Ready, Over } phase = Greeting;
    Socket s = kNone; bool server = false; std::string in, out, part, host, key; std::deque<std::string> inbox; std::shared_ptr<Lookup> lookup; size_t attempt = 0; double since = Now(); std::mt19937 random{ std::random_device{}() };
    ~SocketLink() override { Close(); }
    void Drop(const std::string& why) { if (phase == Over) return; if (error.empty()) error = why; phase = Over; if (s != kNone) { Shut(s); s = kNone; } }
    void Close() override { if (phase == Ready) { Frame(8, ""); Flush(); } Drop("the connection was closed"); }
    void Send(const std::string& m) override { if (phase == Ready) Frame(2, m); }
    bool Receive(std::string& m) override { if (inbox.empty()) return false; m = std::move(inbox.front()); inbox.pop_front(); return true; }

    void Frame(int code, const std::string& m) {
        const char mask = server ? 0 : (char)0x80; out += (char)(0x80 | code);
        if (m.size() < 126) out += (char)(mask | (char)m.size()); else if (m.size() < 65536) { out += (char)(mask | 126); out += (char)(m.size() >> 8); out += (char)m.size(); } else { out += (char)(mask | 127); for (int i = 7; i >= 0; i--) out += (char)((uint64_t)m.size() >> (i * 8)); }
        if (server) { out += m; return; }
        const uint32_t r = random(); char k[4]; memcpy(k, &r, 4); out.append(k, 4); const size_t at = out.size(); out += m; for (size_t i = 0; i < m.size(); i++) out[at + i] ^= k[i & 3];
    }
    bool Unframe() {                    // one frame from `in`; false when there is no complete one
        if (in.size() < 2) return false; const uint8_t a = (uint8_t)in[0], b = (uint8_t)in[1]; uint64_t n = b & 127; size_t at = 2; const bool masked = b & 128;
        if (n == 126) { if (in.size() < 4) return false; n = (uint8_t)in[2] << 8 | (uint8_t)in[3]; at = 4; } else if (n == 127) { if (in.size() < 10) return false; n = 0; for (int i = 2; i < 10; i++) n = n << 8 | (uint8_t)in[i]; at = 10; }
        if (n > kMaxMessage || (a & 0x70) || masked != server) { Drop("the other side sent something that is not understood"); return false; }
        if (in.size() < at + (masked ? 4 : 0) + n) return false;
        std::string m; if (masked) { char k[4]; memcpy(k, &in[at], 4); at += 4; m = in.substr(at, (size_t)n); for (size_t i = 0; i < m.size(); i++) m[i] ^= k[i & 3]; } else m = in.substr(at, (size_t)n);
        in.erase(0, at + (size_t)n); const int code = a & 15; const bool end = a & 128;
        if (code == 8) { Drop("the connection was closed"); return false; } if (code == 9) { Frame(10, m); return true; } if (code == 10) return true;
        if (code == 0 || code == 1 || code == 2) { if (code) part.clear(); part += m; if (part.size() > kMaxMessage) { Drop("a message is too long"); return false; } if (end) { inbox.push_back(std::move(part)); part.clear(); } return true; }
        Drop("the other side sent something that is not understood"); return false;
    }
    void Flush() {
        size_t sent = 0; while (s != kNone && sent < out.size()) { const int n = (int)send(s, out.data() + sent, (int)std::min<size_t>(out.size() - sent, 1 << 16), kFlags); if (n > 0) sent += n; else { if (!Waiting()) { out.clear(); Drop("the connection was lost"); return; } break; } }
        out.erase(0, sent); if (out.size() > 2 * kMaxMessage) Drop("the connection is too slow");
    }
    void Fill() {
        char buffer[1 << 15]; for (int i = 0; i < 64 && s != kNone; i++) { const int n = (int)recv(s, buffer, sizeof buffer, 0); if (n > 0) { in.append(buffer, n); continue; } if (n == 0 || !Waiting()) { while (phase == Ready && Unframe()) {} Drop("the connection was lost"); } return; }
    }
    void Dial() {                       // the next address that belongs to the name
        if (s != kNone) { Shut(s); s = kNone; } auto& f = lookup->found; if (attempt >= f.size()) { Drop(f.empty() ? "there is no computer with that name" : "nobody answered at that address"); return; }
        auto& a = f[attempt++]; s = socket(a.first.ss_family, SOCK_STREAM, 0); if (s == kNone) { Dial(); return; } NoWait(s); int on = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on);
        phase = Dialing; since = Now(); if (connect(s, (sockaddr*)&a.first, a.second) != 0 && !Waiting()) Dial();
    }
    void Greet() {
        const size_t e = in.find("\r\n\r\n"); if (e == std::string::npos) { if (in.size() > 8192) Drop("the other side sent something that is not understood"); return; }
        const std::string head = in.substr(0, e + 2); in.erase(0, e + 4);
        if (server) {
            const std::string k = Header(head, "sec-websocket-key"); if (head.compare(0, 4, "GET ") || k.empty() || Lower(Header(head, "upgrade")).find("websocket") == std::string::npos) { out = "HTTP/1.1 426 Upgrade Required\r\nUpgrade: websocket\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; Flush(); Drop("not a player"); return; }
            out += "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + NetLinks::AcceptKey(k) + "\r\n\r\n";
        } else if (head.compare(0, 12, "HTTP/1.1 101") || Header(head, "sec-websocket-accept") != NetLinks::AcceptKey(key)) { Drop("something else than a game answered at that address"); return; }
        phase = Ready;
    }
    State Poll() override {
        if (phase == Resolving && lookup->done) Dial();
        if (phase == Dialing) {
            fd_set w, x; FD_ZERO(&w); FD_ZERO(&x); FD_SET(s, &w); FD_SET(s, &x); timeval none{}; const int r = select((int)s + 1, nullptr, &w, &x, &none);
            if (r > 0) { int e = 0; socklen_t n = sizeof e; getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&e, &n); if (e || FD_ISSET(s, &x)) Dial();
                else { uint8_t k[16]; for (auto& c : k) c = (uint8_t)random(); key = Base64(k, 16); out = "GET / HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n"; phase = Greeting; since = Now(); } }
            else if (Now() - since > 8) Dial();
        }
        if (phase == Greeting) { Flush(); Fill(); if (phase == Greeting) Greet(); if (phase == Greeting && Now() - since > 8) Drop("nobody answered at that address"); }
        if (phase == Ready) { while (phase == Ready && Unframe()) {} Fill(); while (phase == Ready && Unframe()) {} Flush(); }
        return phase == Ready ? Open : phase == Over ? Closed : Connecting;
    }
};
struct SocketListener : NetListener {
    std::vector<Socket> all; ~SocketListener() override { for (auto s : all) Shut(s); }
    std::unique_ptr<NetLink> Accept() override {
        for (auto l : all) if (Socket s = accept(l, nullptr, nullptr); s != kNone) { NoWait(s); int on = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on); auto r = std::make_unique<SocketLink>(); r->s = s; r->server = true; return r; }
        return nullptr;
    }
};
}
bool NetLinks::CanListen() { return true; }
std::unique_ptr<NetListener> NetLinks::Listen(int port, bool here, std::string& error) {
    Begin(); auto r = std::make_unique<SocketListener>(); Socket s = socket(AF_INET, SOCK_STREAM, 0); if (s == kNone) { error = "the network cannot be used"; return nullptr; } r->all.push_back(s); int on = 1;
#ifdef _WIN32
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&on, sizeof on);    // nobody else may take over the port
#else
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof on);
#endif
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(here ? INADDR_LOOPBACK : INADDR_ANY); NoWait(s);
    if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, 8) != 0) { error = "port " + std::to_string(port) + " is already in use on this computer"; return nullptr; } return r;
}
std::unique_ptr<NetLink> NetLinks::Connect(const std::string& host, int port) {
    Begin(); auto l = std::make_unique<SocketLink>(); l->host = host + ":" + std::to_string(port); l->phase = SocketLink::Resolving; l->lookup = std::make_shared<Lookup>();
    std::thread([job = l->lookup, host, port] {
        addrinfo want{}, *list = nullptr; want.ai_socktype = SOCK_STREAM; if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &want, &list) == 0) for (auto* i = list; i; i = i->ai_next) if (i->ai_family == AF_INET || i->ai_family == AF_INET6) { sockaddr_storage a{}; memcpy(&a, i->ai_addr, i->ai_addrlen); job->found.push_back({ a, (int)i->ai_addrlen }); }
        if (list) freeaddrinfo(list); std::stable_sort(job->found.begin(), job->found.end(), [](auto& a, auto& b) { return a.first.ss_family == AF_INET && b.first.ss_family != AF_INET; }); job->done = true;      // hosts listen on IPv4
    }).detach();
    return l;
}
std::vector<std::string> NetLinks::Addresses() {
    Begin(); std::vector<std::string> r; auto add = [&](const sockaddr* a) { char b[64] = ""; if (a && a->sa_family == AF_INET && inet_ntop(AF_INET, &((const sockaddr_in*)a)->sin_addr, b, sizeof b) && strncmp(b, "127.", 4) && strncmp(b, "169.254.", 8) && std::find(r.begin(), r.end(), b) == r.end()) r.push_back(b); };
#ifdef _WIN32
    char name[256] = ""; gethostname(name, sizeof name - 1); addrinfo want{}, *list = nullptr; want.ai_family = AF_INET; if (getaddrinfo(name, nullptr, &want, &list) == 0) { for (auto* i = list; i; i = i->ai_next) add(i->ai_addr); freeaddrinfo(list); }
#else
    ifaddrs* list = nullptr; if (getifaddrs(&list) == 0) { for (auto* i = list; i; i = i->ifa_next) add(i->ifa_addr); freeifaddrs(list); }
#endif
    return r;
}
#endif
