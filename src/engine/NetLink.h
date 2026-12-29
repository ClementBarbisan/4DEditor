// Connections that carry whole messages in order. Every platform speaks WebSocket, because that is what browsers can join with.
#pragma once
#include <memory>
#include <string>
#include <vector>

struct NetLink {
    enum State { Connecting, Open, Closed };
    virtual ~NetLink() = default;
    virtual State Poll() = 0;                       // call every frame; does the actual sending and receiving
    virtual void Send(const std::string& message) = 0;
    virtual bool Receive(std::string& message) = 0; // also after it closed, until everything has been read
    virtual void Close() = 0;
    std::string error;                              // why it closed, for people to read
    static constexpr size_t kMaxMessage = 4 << 20;
};

struct NetListener {
    virtual ~NetListener() = default;
    virtual std::unique_ptr<NetLink> Accept() = 0;  // null if nobody is waiting. The new link may still be Connecting
};

namespace NetLinks {
bool CanListen();                                   // false in a browser
std::unique_ptr<NetListener> Listen(int port, bool thisComputerOnly, std::string& error);
std::unique_ptr<NetLink> Connect(const std::string& host, int port);        // returns at once
std::vector<std::string> Addresses();               // of this computer in its networks
bool SplitAddress(const std::string& text, std::string& host, int& port);   // "192.168.1.5", "192.168.1.5:7777", "name:80", "[::1]:80"

// Two ends within one program. Time is the test's own, so that a slow computer does not change the result.
struct Wire { double now = 0; float delay = 0; };   // seconds, in each direction
void Pair(const std::shared_ptr<Wire>& wire, std::unique_ptr<NetLink>& a, std::unique_ptr<NetLink>& b);

std::string AcceptKey(const std::string& key);      // the answer to Sec-WebSocket-Key
}
