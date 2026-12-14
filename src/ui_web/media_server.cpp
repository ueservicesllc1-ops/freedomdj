// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include "ui_web/media_server.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fdj {

namespace {

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), int(s.size()), nullptr, 0);
    UINT cp = CP_UTF8;
    if (len <= 0) {
        cp = CP_ACP;
        len = MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), nullptr, 0);
        if (len <= 0) return {};
    }
    std::wstring out(len, L'\0');
    MultiByteToWideChar(cp, (cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0), s.c_str(), int(s.size()), out.data(), len);
    return out;
}

std::string urlDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            unsigned v = 0;
            if (std::sscanf(in.c_str() + i + 1, "%2x", &v) == 1) {
                out.push_back(char(v));
                i += 2;
                continue;
            }
        } else if (in[i] == '+') {
            out.push_back(' ');
            continue;
        }
        out.push_back(in[i]);
    }
    return out;
}

const char* mimeForExt(const std::filesystem::path& p) {
    auto e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (e == ".html") return "text/html; charset=utf-8";
    if (e == ".css")  return "text/css; charset=utf-8";
    if (e == ".js")   return "application/javascript; charset=utf-8";
    if (e == ".svg")  return "image/svg+xml";
    if (e == ".png")  return "image/png";
    if (e == ".jpg" || e == ".jpeg") return "image/jpeg";
    if (e == ".mp4" || e == ".m4v")  return "video/mp4";
    if (e == ".webm") return "video/webm";
    if (e == ".mov")  return "video/quicktime";
    if (e == ".mkv")  return "video/x-matroska";
    if (e == ".mp3")  return "audio/mpeg";
    if (e == ".wav")  return "audio/wav";
    return "application/octet-stream";
}

bool sendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = send(s, data + sent, int(std::min<size_t>(len - sent, 65536)), 0);
        if (n <= 0) return false;
        sent += size_t(n);
    }
    return true;
}

} // namespace

MediaServer::~MediaServer() { stop(); }

bool MediaServer::start(const std::string& webRoot) {
    stop();
    webRoot_ = webRoot;
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; // OS picks free port
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 32) != 0) {
        closesocket(s);
        return false;
    }
    int len = sizeof(addr);
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
    port_ = ntohs(addr.sin_port);
    listenSock_ = uintptr_t(s);
    stop_.store(false);
    thread_ = std::thread(&MediaServer::acceptLoop, this);
    return true;
}

void MediaServer::stop() {
    stop_.store(true);
    if (listenSock_ != ~uintptr_t(0)) {
        closesocket(SOCKET(listenSock_));
        listenSock_ = ~uintptr_t(0);
    }
    if (thread_.joinable()) thread_.join();
}

void MediaServer::acceptLoop() {
    while (!stop_.load()) {
        SOCKET c = accept(SOCKET(listenSock_), nullptr, nullptr);
        if (c == INVALID_SOCKET) break;
        std::thread(&MediaServer::handleClient, this, uintptr_t(c)).detach();
    }
}

void MediaServer::handleClient(uintptr_t sockVal) {
    SOCKET s = SOCKET(sockVal);
    DWORD timeout = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    char reqBuf[4096];
    int n = recv(s, reqBuf, sizeof(reqBuf) - 1, 0);
    if (n <= 0) { closesocket(s); return; }
    reqBuf[n] = '\0';
    std::string req(reqBuf, size_t(n));

    // Parse "GET /path HTTP/1.1" or "HEAD /path HTTP/1.1"
    size_t sp1 = req.find(' '), sp2 = (sp1 != std::string::npos) ? req.find(' ', sp1 + 1) : std::string::npos;
    if (sp1 == std::string::npos || sp2 == std::string::npos) { closesocket(s); return; }
    bool isHead = (req.compare(0, sp1, "HEAD") == 0);
    std::string target = req.substr(sp1 + 1, sp2 - sp1 - 1);

    std::filesystem::path filePath;
    if (target.rfind("/media?p=", 0) == 0) {
        std::string decoded = urlDecode(target.substr(9));
        filePath = std::filesystem::path(utf8ToWide(decoded));
    } else {
        std::string rel = (target == "/" || target.empty()) ? "index.html" : target.substr(1);
        auto q = rel.find('?');
        if (q != std::string::npos) rel.resize(q);
        if (rel.find("..") != std::string::npos) { closesocket(s); return; }
        filePath = std::filesystem::path(webRoot_) / rel;
    }

    std::ifstream f(filePath, std::ios::binary | std::ios::ate);
    if (!f) {
        const char* nf = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAll(s, nf, std::strlen(nf));
        closesocket(s);
        return;
    }
    uint64_t total = uint64_t(f.tellg());
    uint64_t start = 0, end = total ? total - 1 : 0;
    bool hasRange = false;

    // Parse Range: bytes=start-end
    size_t rpos = req.find("Range: bytes=");
    if (rpos == std::string::npos) rpos = req.find("range: bytes=");
    if (rpos != std::string::npos) {
        hasRange = true;
        const char* p = req.c_str() + rpos + 13;
        unsigned long long rs = 0, re = 0;
        int matched = std::sscanf(p, "%llu-%llu", &rs, &re);
        if (matched >= 1 && rs < total) {
            start = rs;
            end = (matched == 2 && re < total && re >= rs) ? re : (total - 1);
        }
    }

    uint64_t len = (total > 0 && end >= start) ? (end - start + 1) : 0;
    char hdr[512];
    if (hasRange) {
        std::snprintf(hdr, sizeof(hdr),
            "HTTP/1.1 206 Partial Content\r\n"
            "Content-Type: %s\r\n"
            "Accept-Ranges: bytes\r\n"
            "Content-Range: bytes %llu-%llu/%llu\r\n"
            "Content-Length: %llu\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Connection: close\r\n\r\n",
            mimeForExt(filePath), (unsigned long long)start, (unsigned long long)end,
            (unsigned long long)total, (unsigned long long)len);
    } else {
        std::snprintf(hdr, sizeof(hdr),
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: %s\r\n"
            "Accept-Ranges: bytes\r\n"
            "Content-Length: %llu\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Connection: close\r\n\r\n",
            mimeForExt(filePath), (unsigned long long)len);
    }

    if (sendAll(s, hdr, std::strlen(hdr)) && !isHead && len > 0) {
        f.seekg(std::streamoff(start), std::ios::beg);
        std::vector<char> chunk(131072);
        uint64_t rem = len;
        while (rem > 0) {
            size_t toRead = size_t(std::min<uint64_t>(rem, chunk.size()));
            f.read(chunk.data(), std::streamsize(toRead));
            std::streamsize got = f.gcount();
            if (got <= 0) break;
            if (!sendAll(s, chunk.data(), size_t(got))) break;
            rem -= uint64_t(got);
        }
    }
    closesocket(s);
}

} // namespace fdj
