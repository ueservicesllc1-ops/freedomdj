#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace fdj_updater {

inline constexpr const char* kAppVersion = "1.3.0";
inline constexpr const char* kGithubOwner = "ueservicesllc1-ops";
inline constexpr const char* kGithubRepo  = "freedomdj";

struct UpdateInfo {
    bool ok = false;
    bool available = false;
    std::string currentVersion = kAppVersion;
    std::string latestVersion;
    std::string downloadUrl;
    std::string releaseNotes;
    std::string error;
};

inline std::vector<int> parseSemver(const std::string& v) {
    std::string s = v;
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    std::vector<int> out;
    std::stringstream ss(s);
    std::string part;
    while (std::getline(ss, part, '.')) {
        try { out.push_back(std::stoi(part)); } catch (...) { out.push_back(0); }
    }
    while (out.size() < 3) out.push_back(0);
    return out;
}

inline bool isNewerVersion(const std::string& latest, const std::string& current) {
    auto a = parseSemver(latest), b = parseSemver(current);
    for (size_t i = 0; i < 3; ++i) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}

inline std::wstring toWide(const std::string& u8) {
    if (u8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), int(u8.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), int(u8.size()), w.data(), n);
    return w;
}

inline UpdateInfo checkGithubRelease() {
    UpdateInfo info;
    HINTERNET hSess = WinHttpOpen(L"FreedomDJ-Pro-Updater/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!hSess) { info.error = "WinHTTP init failed"; return info; }

    HINTERNET hConn = WinHttpConnect(hSess, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConn) { WinHttpCloseHandle(hSess); info.error = "Cannot connect to GitHub"; return info; }

    std::wstring path = toWide(std::string("/repos/") + kGithubOwner + "/" + kGithubRepo + "/releases/latest");
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) { WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); info.error = "Request failed"; return info; }

    WinHttpAddRequestHeaders(hReq, L"Accept: application/vnd.github+json\r\n", -1L, WINHTTP_ADDREQ_FLAG_ADD);
    BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0)
           && WinHttpReceiveResponse(hReq, nullptr);
    DWORD status = 0, sz = sizeof(status);
    if (ok) WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);

    std::string body;
    if (ok && status == 200) {
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) body.append(chunk.data(), read);
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);

    if (status == 404) {
        info.ok = true;
        info.available = false;
        info.latestVersion = kAppVersion;
        return info;
    }
    if (!ok || status != 200 || body.empty()) {
        info.error = "GitHub HTTP " + std::to_string(status);
        return info;
    }

    try {
        auto j = nlohmann::json::parse(body);
        info.ok = true;
        info.latestVersion = j.value("tag_name", std::string(kAppVersion));
        info.releaseNotes = j.value("body", std::string());
        if (j.contains("assets") && j["assets"].is_array()) {
            for (const auto& a : j["assets"]) {
                std::string name = a.value("name", "");
                std::string dl = a.value("browser_download_url", "");
                if (name.size() > 4 && name.substr(name.size() - 4) == ".exe" && !dl.empty()) {
                    info.downloadUrl = dl;
                    break;
                }
            }
        }
        info.available = !info.downloadUrl.empty() && isNewerVersion(info.latestVersion, kAppVersion);
    } catch (...) {
        info.error = "Invalid GitHub JSON";
    }
    return info;
}

inline bool downloadFile(const std::string& url, const std::wstring& destPath, std::function<void(int)> onPct) {
    std::wstring wurl = toWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, pathBuf[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return false;

    HINTERNET hSess = WinHttpOpen(L"FreedomDJ-Pro-Updater/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!hSess) return false;
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSess, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    HINTERNET hConn = WinHttpConnect(hSess, host, uc.nPort, 0);
    if (!hConn) { WinHttpCloseHandle(hSess); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return false; }

    bool success = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD status = 0, sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);
        wchar_t lenBuf[64] = {}; DWORD lenSz = sizeof(lenBuf);
        uint64_t total = 0;
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, lenBuf, &lenSz, nullptr)) {
            total = _wcstoui64(lenBuf, nullptr, 10);
        }
        if (status == 200) {
            std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
            if (out) {
                uint64_t got = 0;
                int lastPct = -1;
                std::vector<char> buf(65536);
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                    DWORD toRead = std::min<DWORD>(avail, DWORD(buf.size()));
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, buf.data(), toRead, &read) || read == 0) break;
                    out.write(buf.data(), read);
                    got += read;
                    if (total > 0 && onPct) {
                        int pct = int((got * 100) / total);
                        if (pct != lastPct) { lastPct = pct; onPct(pct); }
                    }
                }
                out.close();
                success = (got > 100000);
            }
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    return success;
}

inline std::string fetchUrlString(const std::string& url) {
    std::wstring wurl = toWide(url);
    URL_COMPONENTS uc{}; uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, pathBuf[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return {};
    HINTERNET hSess = WinHttpOpen(L"FreedomDJ-Pro/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!hSess) return {};
    HINTERNET hConn = WinHttpConnect(hSess, host, uc.nPort, 0);
    if (!hConn) { WinHttpCloseHandle(hSess); return {}; }
    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    std::string body;
    if (hReq && WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) body.append(chunk.data(), read);
        }
    }
    if (hReq) WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    return body;
}

} // namespace fdj_updater
