// Freedom DJ - GPL-3.0-or-later
// Lightweight 127.0.0.1 HTTP/1.1 Range server for UI assets + zero-lag GPU <video> streaming.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace fdj {

class MediaServer {
public:
    MediaServer() = default;
    ~MediaServer();

    bool start(const std::string& webRoot);
    void stop();
    uint16_t port() const { return port_; }
    std::string baseUrl() const { return "http://127.0.0.1:" + std::to_string(port_); }

private:
    void acceptLoop();
    void handleClient(uintptr_t sock);

    std::string webRoot_;
    uintptr_t listenSock_ = ~uintptr_t(0);
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

} // namespace fdj
