// Freedom DJ - GPL-3.0-or-later
// Native Windows C++20 Pro Audio Host + Microsoft Edge WebView2 GPU UI & Video.
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <mmsystem.h>

#include <WebView2.h>
#include <nlohmann/json.hpp>

#include "analysis/analyzer.h"
#include "engine/engine.h"
#include "library/library.h"
#include "ui_web/media_server.h"
#include "ui_web/updater.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using json = nlohmann::json;

namespace {

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), out.data(), n);
    return out;
}

std::string pathToUtf8(const std::filesystem::path& p) {
    return wideToUtf8(p.wstring());
}

std::filesystem::path utf8ToPath(const std::string& s) {
    return std::filesystem::path(utf8ToWide(s));
}

bool isMediaExt(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    for (auto& c : ext) c = towlower(c);
    return ext == L".mp3" || ext == L".wav" || ext == L".flac" ||
           ext == L".mp4" || ext == L".mov" || ext == L".m4v" ||
           ext == L".wmv" || ext == L".m4a" || ext == L".aac" || ext == L".mkv" || ext == L".webm";
}

bool isVideoExt(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    for (auto& c : ext) c = towlower(c);
    return ext == L".mp4" || ext == L".mov" || ext == L".m4v" || ext == L".wmv" || ext == L".mkv" || ext == L".webm";
}

std::string knownFolderUtf8(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        std::wstring w(p);
        CoTaskMemFree(p);
        return wideToUtf8(w);
    }
    return "C:\\";
}

std::string openCustomDialogUtf8(HWND owner, const wchar_t* filter) {
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) return wideToUtf8(file);
    return {};
}

std::vector<std::string> openMultiFilesDialogUtf8(HWND owner, const wchar_t* filter) {
    std::vector<wchar_t> buf(32768, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = DWORD(buf.size());
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    std::vector<std::string> out;
    if (!GetOpenFileNameW(&ofn)) return out;
    const wchar_t* p = buf.data();
    std::wstring first(p);
    p += first.size() + 1;
    if (*p == L'\0') {
        out.push_back(wideToUtf8(first));
    } else {
        std::filesystem::path dir(first);
        while (*p != L'\0') {
            std::wstring name(p);
            out.push_back(pathToUtf8(dir / name));
            p += name.size() + 1;
        }
    }
    return out;
}

std::string openFileDialogUtf8(HWND owner) {
    return openCustomDialogUtf8(owner, L"Audio & Video\0*.mp3;*.wav;*.flac;*.mp4;*.mov;*.m4v;*.m4a;*.aac;*.wmv;*.mkv;*.webm\0All Files\0*.*\0");
}

// Minimal COM callback helper (no WRL/ATL dependency)
template <typename Interface, typename Arg1, typename Arg2, typename Fn>
class Callback2 : public Interface {
public:
    explicit Callback2(Fn fn) : fn_(std::move(fn)) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --ref_; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == __uuidof(Interface)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Arg1 a1, Arg2 a2) override { return fn_(a1, a2); }
private:
    std::atomic<ULONG> ref_{1};
    Fn fn_;
};

template <typename Interface, typename Arg1, typename Arg2, typename Fn>
Interface* makeCallback(Fn&& fn) {
    return new Callback2<Interface, Arg1, Arg2, std::decay_t<Fn>>(std::forward<Fn>(fn));
}

struct PendingTrackLoad {
    int deck = 0;
    uint64_t gen = 0;
    std::string path;
    std::unique_ptr<fdj::Track> track;
    fdj::Analysis analysis;
};

struct MonitorInfo {
    std::string label;
    RECT rc{};
    bool primary = false;
};

std::vector<MonitorInfo> enumerateMonitors() {
    std::vector<MonitorInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hm, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto* out = reinterpret_cast<std::vector<MonitorInfo>*>(lp);
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            int w = mi.rcMonitor.right - mi.rcMonitor.left;
            int h = mi.rcMonitor.bottom - mi.rcMonitor.top;
            bool prim = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            char buf[128];
            std::snprintf(buf, sizeof(buf), "Display %d (%dx%d)%s",
                          int(out->size()) + 1, w, h, prim ? " [Primary]" : " [HDMI / External]");
            out->push_back({buf, mi.rcMonitor, prim});
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&list));
    return list;
}

struct Host {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    ICoreWebView2Environment* wvEnv = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;

    // Independent HDMI / 2nd-Screen Video Output window
    HWND videoHwnd = nullptr;
    ICoreWebView2Controller* videoController = nullptr;
    ICoreWebView2* videoWebview = nullptr;
    bool videoOutVisible = false;
    int selectedMonitor = -1; // -1 = Auto (first non-primary HDMI monitor!)
    float curXf = 0.5f;
    std::string curTransition = "fade";
    bool curBlackout = false;
    json curLyricsState = {
        {"mode", "dj"},
        {"text", ""},
        {"bgType", "gradient"},
        {"bgVal", "linear-gradient(135deg, #0b1c36 0%, #1a0b2e 50%, #090d16 100%)"},
        {"bgMedia", ""},
        {"scrim", 0.35},
        {"font", "Segoe UI"},
        {"size", 5.2},
        {"color", "#ffffff"},
        {"upper", false},
        {"pos", "center"},
        {"anim", "fade"}
    };
    std::array<bool, 2> deckIsVideo{false, false};

    std::filesystem::path exeDir;
    std::filesystem::path dataDir;
    std::mutex uiMsgMtx;
    std::vector<json> pendingUiMsgs;
    std::string pendingUpdateUrl;
    std::atomic<bool> updateBusy{false};

    void queueUiMsg(const json& j) {
        std::lock_guard<std::mutex> lk(uiMsgMtx);
        pendingUiMsgs.push_back(j);
    }

    std::string dataFile(const std::string& name) const {
        return pathToUtf8(dataDir / utf8ToPath(name));
    }

    void initAppPaths() {
        wchar_t exeBuf[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
        exeDir = std::filesystem::path(exeBuf).parent_path();
        std::error_code ec;
        if (std::filesystem::exists(exeDir / "web", ec)) {
            // Installed mode: writable user data lives in %APPDATA%\FreedomDJ
            std::filesystem::path appData = utf8ToPath(knownFolderUtf8(FOLDERID_RoamingAppData));
            dataDir = appData / "FreedomDJ";
            std::filesystem::create_directories(dataDir, ec);
            // Seed initial songs & background collections on first launch
            auto seedDir = exeDir / "seed";
            if (!std::filesystem::exists(dataDir / "freedomdj_songs.json", ec) &&
                std::filesystem::exists(seedDir / "freedomdj_songs.json", ec)) {
                std::filesystem::copy_file(seedDir / "freedomdj_songs.json", dataDir / "freedomdj_songs.json", ec);
            }
            if (!std::filesystem::exists(dataDir / "freedomdj_bg_collections.json", ec) &&
                std::filesystem::exists(seedDir / "freedomdj_bg_collections.json", ec)) {
                std::ifstream in(seedDir / "freedomdj_bg_collections.json");
                try {
                    json cols; in >> cols;
                    if (cols.is_array()) {
                        for (auto& c : cols) {
                            if (c.contains("items") && c["items"].is_array()) {
                                for (auto& it : c["items"]) {
                                    std::string p = it.value("path", "");
                                    if (!p.empty() && p.find(':') == std::string::npos) {
                                        it["path"] = pathToUtf8(exeDir / utf8ToPath(p));
                                    }
                                }
                            }
                        }
                        std::ofstream out(dataDir / "freedomdj_bg_collections.json", std::ios::trunc);
                        if (out) out << cols.dump(2);
                    }
                } catch (...) {}
            }
        } else {
            // Dev mode inside d:\freedomdj\build\...
            dataDir = "d:/freedomdj";
        }
        std::filesystem::create_directories(dataDir / "recordings", ec);
    }

    void checkUpdatesAsync(bool silent) {
        if (updateBusy.exchange(true)) return;
        std::thread([this, silent]() {
            auto info = fdj_updater::checkGithubRelease();
            updateBusy = false;
            if (info.available) pendingUpdateUrl = info.downloadUrl;
            if (!silent || info.available) {
                queueUiMsg({
                    {"type", "updateInfo"},
                    {"ok", info.ok},
                    {"available", info.available},
                    {"current", info.currentVersion},
                    {"latest", info.latestVersion},
                    {"url", info.downloadUrl},
                    {"notes", info.releaseNotes},
                    {"error", info.error}
                });
            }
        }).detach();
    }

    void installUpdateAsync(const std::string& url) {
        if (url.empty() || updateBusy.exchange(true)) return;
        std::thread([this, url]() {
            wchar_t tmpDir[MAX_PATH] = {};
            GetTempPathW(MAX_PATH, tmpDir);
            std::wstring dest = std::wstring(tmpDir) + L"FreedomDJ_Pro_Update.exe";
            queueUiMsg({{"type", "updateProgress"}, {"pct", 0}, {"status", "Descargando actualización..."}});
            bool ok = fdj_updater::downloadFile(url, dest, [this](int pct) {
                queueUiMsg({{"type", "updateProgress"}, {"pct", pct}, {"status", "Descargando: " + std::to_string(pct) + "%"}});
            });
            updateBusy = false;
            if (ok) {
                queueUiMsg({{"type", "updateProgress"}, {"pct", 100}, {"status", "Instalando y reiniciando..."}});
                ShellExecuteW(nullptr, L"open", dest.c_str(), L"/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS", nullptr, SW_SHOWNORMAL);
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            } else {
                queueUiMsg({{"type", "updateProgress"}, {"pct", -1}, {"status", "Error al descargar la actualización"}});
            }
        }).detach();
    }

    fdj::Engine engine;
    fdj::Library library;
    fdj::MediaServer server;

    std::vector<fdj::DeviceInfo> wasapiDevs;
    std::vector<std::string> asioDevs;
    std::string audioStatus = "WASAPI 48kHz";
    bool audioOk = false;
    bool stemsMode = false;

    std::mutex loadMtx;
    std::vector<PendingTrackLoad> readyLoads;
    std::array<std::atomic<uint64_t>, 2> loadGen{0, 0};
    std::array<std::string, 2> deckPaths;
    std::array<float, 2> vuSmooth{0.f, 0.f};
    float masterVuSmooth = 0.f;

    void postJson(const json& j) {
        if (!webview) return;
        std::wstring w = utf8ToWide(j.dump());
        webview->PostWebMessageAsJson(w.c_str());
    }

    void postVideoJson(const json& j) {
        if (!videoWebview) return;
        std::wstring w = utf8ToWide(j.dump());
        videoWebview->PostWebMessageAsJson(w.c_str());
    }

    void sendVideoInit() {
        json dks = json::array();
        for (int d = 0; d < 2; ++d) dks.push_back({{"path", deckPaths[d]}, {"isVideo", deckIsVideo[d]}});
        postVideoJson({
            {"type", "videoInit"},
            {"mediaBase", server.baseUrl()},
            {"xf", curXf},
            {"transition", curTransition},
            {"blackout", curBlackout},
            {"lyricsState", curLyricsState},
            {"decks", dks}
        });
    }

    void prewarmVideoOutWindow() {
        if (videoHwnd || !wvEnv) return;
        videoHwnd = CreateWindowExW(
            0, L"FreedomDJVideoOutClass", L"Freedom Studios - HDMI Video Output", WS_POPUP,
            0, 0, 1280, 720, nullptr, nullptr, hInst, nullptr);
        if (!videoHwnd) return;
        // Keep hidden until user clicks HDMI TV -> opens in <20ms!
        auto* ctrlH = makeCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
            [this](HRESULT hr2, ICoreWebView2Controller* ctrl) -> HRESULT {
                if (FAILED(hr2) || !ctrl) return hr2;
                videoController = ctrl;
                videoController->AddRef();
                videoController->get_CoreWebView2(&videoWebview);
                ICoreWebView2Settings* st = nullptr;
                if (SUCCEEDED(videoWebview->get_Settings(&st)) && st) {
                    st->put_IsStatusBarEnabled(FALSE);
                    st->put_AreDefaultContextMenusEnabled(FALSE);
                    st->Release();
                }
                RECT crc{}; GetClientRect(videoHwnd, &crc);
                videoController->put_Bounds(crc);
                videoController->put_IsVisible(videoOutVisible ? TRUE : FALSE);
                EventRegistrationToken tok{};
                auto* mh = makeCallback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                    [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                        LPWSTR raw = nullptr;
                        if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                            try {
                                auto m = json::parse(wideToUtf8(raw));
                                if (m.value("cmd", "") == "videoReady") sendVideoInit();
                            } catch (...) {}
                            CoTaskMemFree(raw);
                        }
                        return S_OK;
                    });
                videoWebview->add_WebMessageReceived(mh, &tok);
                std::wstring url = utf8ToWide(server.baseUrl() + "/video_out.html");
                videoWebview->Navigate(url.c_str());
                return S_OK;
            });
        wvEnv->CreateCoreWebView2Controller(videoHwnd, ctrlH);
    }

    void toggleVideoOut(bool open, int monitorOverride = -2) {
        if (monitorOverride != -2) selectedMonitor = monitorOverride;
        if (!open) {
            videoOutVisible = false;
            if (videoController) videoController->put_IsVisible(FALSE);
            if (videoHwnd) ShowWindow(videoHwnd, SW_HIDE);
            postJson({{"type", "videoOutState"}, {"open", false}});
            return;
        }

        auto mons = enumerateMonitors();
        int targetIdx = -1;
        if (selectedMonitor >= 0 && selectedMonitor < int(mons.size())) {
            targetIdx = selectedMonitor;
        } else {
            for (int i = 0; i < int(mons.size()); ++i) {
                if (!mons[i].primary) { targetIdx = i; break; }
            }
        }

        bool useFullscreenOnHdmi = (targetIdx >= 0 && (selectedMonitor >= 0 || !mons[targetIdx].primary));
        RECT rc{120, 80, 1080, 620};
        DWORD style = WS_OVERLAPPEDWINDOW;
        if (useFullscreenOnHdmi) {
            rc = mons[targetIdx].rc;
            style = WS_POPUP;
        }

        if (!videoHwnd) prewarmVideoOutWindow();
        if (videoHwnd) {
            SetWindowLongW(videoHwnd, GWL_STYLE, style);
            SetWindowLongW(videoHwnd, GWL_EXSTYLE, useFullscreenOnHdmi ? WS_EX_TOPMOST : 0);
            SetWindowPos(videoHwnd, useFullscreenOnHdmi ? HWND_TOPMOST : HWND_NOTOPMOST,
                         rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            ShowWindow(videoHwnd, SW_SHOW);
            if (videoController) {
                RECT crc{}; GetClientRect(videoHwnd, &crc);
                videoController->put_Bounds(crc);
                videoController->put_IsVisible(TRUE);
            }
        }

        videoOutVisible = true;
        // Send full state (video_out.html only reloads <video> if URL actually changed!)
        sendVideoInit();
        std::string monLabel = (targetIdx >= 0 && useFullscreenOnHdmi) ? mons[targetIdx].label : "Windowed Preview (No 2nd HDMI detected)";
        postJson({{"type", "videoOutState"}, {"open", true}, {"monitor", monLabel}});
    }

    void startAudio(int devIdx, unsigned bufFrames, bool monoSplit) {
        engine.stop();
        int nW = int(wasapiDevs.size());
        if (devIdx < nW) {
            audioOk = engine.start(bufFrames, devIdx, monoSplit);
            audioStatus = audioOk ? (engine.activeWasapiName() + " (WASAPI)") : "WASAPI error";
        } else {
            int ai = devIdx - nW;
            if (ai >= 0 && ai < int(asioDevs.size())) {
                audioOk = engine.startAsio(asioDevs[ai], bufFrames, monoSplit);
                audioStatus = audioOk ? (engine.asioInfo().driver + " (ASIO)") : ("ASIO: " + engine.asioInfo().error);
            }
        }
        postJson({{"type", "audioStatus"}, {"ok", audioOk}, {"text", audioStatus}});
    }

    void loadDeckAsync(int d, const std::string& utf8Path) {
        if (d < 0 || d > 1 || utf8Path.empty()) return;
        uint64_t gen = ++loadGen[d];
        postJson({{"type", "deckLoading"}, {"deck", d}, {"name", pathToUtf8(utf8ToPath(utf8Path).stem())}});
        std::thread([this, d, gen, utf8Path]() {
            PendingTrackLoad res;
            res.deck = d;
            res.gen = gen;
            res.path = utf8Path;
            res.track = fdj::loadTrack(utf8Path, fdj::Engine::kSampleRate);
            if (res.track) res.analysis = fdj::analyzeTrack(*res.track, 6000);
            std::lock_guard<std::mutex> lk(loadMtx);
            readyLoads.push_back(std::move(res));
        }).detach();
    }

    void pollLoads() {
        std::vector<PendingTrackLoad> ready;
        {
            std::lock_guard<std::mutex> lk(loadMtx);
            if (readyLoads.empty()) return;
            ready.swap(readyLoads);
        }
        for (auto& r : ready) {
            // Discard stale background loads if a newer track was requested for this deck!
            if (r.gen != loadGen[r.deck].load()) continue;
            if (!r.track) {
                postJson({{"type", "deckError"}, {"deck", r.deck}, {"msg", "Cannot decode file"}});
                continue;
            }
            double dur = r.track->seconds();
            engine.deck(r.deck).load(std::move(r.track));
            if (r.analysis.bpm > 0) engine.deck(r.deck).setGrid(r.analysis.bpm, r.analysis.firstBeatSec);
            deckPaths[r.deck] = r.path;

            auto& m = library.upsert(r.path);
            m.bpm = r.analysis.bpm;
            m.firstBeatSec = r.analysis.firstBeatSec;
            m.durationSec = dur;
            if (!r.analysis.key.empty()) { m.key = r.analysis.key; m.camelot = r.analysis.camelot; }
            library.recordPlayed(r.path);

            std::vector<int> peaks, rms, hiBand;
            peaks.reserve(r.analysis.waveform.size());
            rms.reserve(r.analysis.waveform.size());
            hiBand.reserve(r.analysis.waveform.size());
            for (const auto& b : r.analysis.waveform) {
                float pk = std::max(std::fabs(b.min), std::fabs(b.max));
                peaks.push_back(std::clamp(int(std::lrint(pk * 255.0f)), 0, 255));
                rms.push_back(std::clamp(int(std::lrint(b.rms * 255.0f)), 0, 255));
                hiBand.push_back(std::clamp(int(std::lrint(b.high * 255.0f)), 0, 255));
            }

            auto p = utf8ToPath(r.path);
            deckIsVideo[r.deck] = isVideoExt(p);
            json loadedMsg = {
                {"type", "deckLoaded"},
                {"deck", r.deck},
                {"path", r.path},
                {"title", pathToUtf8(p.stem())},
                {"isVideo", deckIsVideo[r.deck]},
                {"bpm", r.analysis.bpm},
                {"firstBeat", r.analysis.firstBeatSec},
                {"key", r.analysis.key},
                {"camelot", r.analysis.camelot},
                {"duration", dur},
                {"waveform", peaks},
                {"wfRms", rms},
                {"wfHigh", hiBand}
            };
            postJson(loadedMsg);
            postVideoJson({{"type", "deckLoaded"}, {"deck", r.deck}, {"path", r.path}, {"isVideo", deckIsVideo[r.deck]}});
        }
    }

    void sendDirListing(const std::string& utf8Dir) {
        std::filesystem::path dir = utf8ToPath(utf8Dir);
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec)) return;

        json items = json::array();
        std::vector<std::filesystem::directory_entry> dirs, files;
        for (auto& e : std::filesystem::directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (e.is_directory(ec)) dirs.push_back(e);
            else if (e.is_regular_file(ec) && isMediaExt(e.path())) files.push_back(e);
        }
        auto cmp = [](const auto& a, const auto& b) { return a.path().wstring() < b.path().wstring(); };
        std::sort(dirs.begin(), dirs.end(), cmp);
        std::sort(files.begin(), files.end(), cmp);

        for (const auto& e : dirs) {
            items.push_back({{"name", pathToUtf8(e.path().filename())}, {"path", pathToUtf8(e.path())}, {"isDir", true}, {"mtime", 0}, {"size", 0}});
        }
        for (const auto& e : files) {
            std::string p8 = pathToUtf8(e.path());
            const fdj::TrackMeta* m = library.find(p8);
            std::error_code fec;
            uint64_t fsize = e.file_size(fec);
            if (fec) fsize = 0;
            int64_t mtime = 0;
            auto fwt = e.last_write_time(fec);
            if (!fec) {
                mtime = std::chrono::duration_cast<std::chrono::seconds>(fwt.time_since_epoch()).count();
            }
            items.push_back({
                {"name", pathToUtf8(e.path().filename())},
                {"title", pathToUtf8(e.path().stem())},
                {"path", p8},
                {"ext", pathToUtf8(e.path().extension())},
                {"isDir", false},
                {"isVideo", isVideoExt(e.path())},
                {"size", fsize},
                {"mtime", mtime},
                {"bpm", m ? m->bpm : 0.0},
                {"key", m ? m->camelot : ""},
                {"duration", m ? m->durationSec : 0.0},
                {"rating", m ? m->rating : 0},
                {"plays", m ? m->playCount : 0}
            });
        }
        postJson({
            {"type", "dirListing"},
            {"dir", pathToUtf8(dir)},
            {"parent", dir.has_parent_path() ? pathToUtf8(dir.parent_path()) : ""},
            {"items", items}
        });
    }

    json loadSongsDb() {
        std::ifstream in(utf8ToPath(dataFile("freedomdj_songs.json")));
        if (in) {
            try { json j; in >> j; if (j.is_array()) return j; } catch (...) {}
        }
        return json::array();
    }

    void saveSongsDb(const json& songs) {
        std::ofstream out(utf8ToPath(dataFile("freedomdj_songs.json")), std::ios::trunc);
        if (out) out << songs.dump(2);
    }

    json loadImagesDb() {
        std::ifstream in(utf8ToPath(dataFile("freedomdj_images.json")));
        if (in) {
            try { json j; in >> j; if (j.is_array()) return j; } catch (...) {}
        }
        return json::array();
    }

    void saveImagesDb(const json& imgs) {
        std::ofstream out(utf8ToPath(dataFile("freedomdj_images.json")), std::ios::trunc);
        if (out) out << imgs.dump(2);
    }

    json loadBgCollectionsDb() {
        std::ifstream in(utf8ToPath(dataFile("freedomdj_bg_collections.json")));
        if (in) {
            try { json j; in >> j; if (j.is_array() && !j.empty()) return j; } catch (...) {}
        }
        json starter = json::array({
            {{"id", "col_general"}, {"name", "General"}, {"items", json::array()}}
        });
        saveBgCollectionsDb(starter);
        return starter;
    }

    void saveBgCollectionsDb(const json& cols) {
        std::ofstream out(utf8ToPath(dataFile("freedomdj_bg_collections.json")), std::ios::trunc);
        if (out) out << cols.dump(2);
    }

    json loadSessionDb() {
        std::ifstream in(utf8ToPath(dataFile("freedomdj_session.json")));
        if (in) {
            try { json j; in >> j; if (j.is_object()) return j; } catch (...) {}
        }
        return json::object();
    }

    void saveSessionDb(const json& sess) {
        std::ofstream out(utf8ToPath(dataFile("freedomdj_session.json")), std::ios::trunc);
        if (out) out << sess.dump(2);
    }

    void sendInit() {
        json drives = json::array();
        DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (mask & (1u << i)) {
                char d[4] = { char('A' + i), ':', '\\', 0 };
                drives.push_back(std::string(d));
            }
        }
        json audioDevs = json::array();
        for (const auto& w : wasapiDevs) audioDevs.push_back(w.name + " (WASAPI)");
        for (const auto& a : asioDevs)   audioDevs.push_back(a + " (ASIO)");

        json pads = json::array();
        for (int i = 0; i < fdj::Sampler::kPads; ++i) pads.push_back(engine.sampler().padName(i));

        std::string musicDir = knownFolderUtf8(FOLDERID_Music);
        std::string videosDir = knownFolderUtf8(FOLDERID_Videos);
        std::string deskDir = knownFolderUtf8(FOLDERID_Desktop);
        std::string dlDir = knownFolderUtf8(FOLDERID_Downloads);

        json monsJ = json::array();
        monsJ.push_back("Auto (HDMI / 2nd Monitor)");
        for (const auto& mi : enumerateMonitors()) monsJ.push_back(mi.label);

        std::error_code bibEc;
        std::string biblesDir = std::filesystem::exists(exeDir / "bibles", bibEc)
            ? pathToUtf8(exeDir / "bibles")
            : "d:/freedomdj/bibles";

        json sess = loadSessionDb();
        std::string startDir = videosDir;
        std::string savedDir = sess.value("currentDir", "");
        if (!savedDir.empty() && std::filesystem::exists(utf8ToPath(savedDir), bibEc)) {
            startDir = savedDir;
        }

        postJson({
            {"type", "init"},
            {"mediaBase", server.baseUrl()},
            {"drives", drives},
            {"folders", {{"downloads", dlDir}, {"music", musicDir}, {"videos", videosDir}, {"desktop", deskDir}, {"tests", "d:\\freedomdj\\tests\\data"}}},
            {"audioDevices", audioDevs},
            {"audioStatus", audioStatus},
            {"audioOk", audioOk},
            {"monitors", monsJ},
            {"appVersion", fdj_updater::kAppVersion},
            {"songsFile", dataFile("freedomdj_songs.json")},
            {"biblesDir", biblesDir},
            {"session", sess},
            {"images", loadImagesDb()},
            {"bgCollections", loadBgCollectionsDb()},
            {"samplerPads", pads}
        });
        sendDirListing(startDir);
        checkUpdatesAsync(true); // Silent background check against GitHub Releases!
    }

    void handleMessage(const std::string& raw, const std::vector<std::string>& droppedFiles = {}) {
        json msg;
        try { msg = json::parse(raw); } catch (...) { return; }
        std::string cmd = msg.value("cmd", "");
        int d = std::clamp(msg.value("deck", 0), 0, 1);

        if (cmd == "ready") sendInit();
        else if (cmd == "listDir") sendDirListing(msg.value("dir", ""));
        else if (cmd == "load") loadDeckAsync(d, msg.value("path", ""));
        else if (cmd == "openDialog") {
            auto p = openFileDialogUtf8(hwnd);
            if (!p.empty()) loadDeckAsync(d, p);
        }
        else if (cmd == "togglePlay") engine.deck(d).togglePlay();
        else if (cmd == "play")       engine.deck(d).play();
        else if (cmd == "pause")      engine.deck(d).pause();
        else if (cmd == "cue")        engine.deck(d).cue();
        else if (cmd == "setCue")     engine.deck(d).setCue();
        else if (cmd == "seek")       engine.deck(d).seekSeconds(msg.value("sec", 0.0));
        else if (cmd == "sync") {
            if (engine.sync(d)) postJson({{"type", "rateUpdate"}, {"deck", d}, {"rate", engine.deck(d).rate()}});
        }
        else if (cmd == "rate")       engine.deck(d).setRate(msg.value("val", 1.0));
        else if (cmd == "keyLock")    engine.deck(d).setKeyLock(msg.value("on", false));
        else if (cmd == "loop")       engine.deck(d).loopBeats(msg.value("beats", 4.0));
        else if (cmd == "loopOff")    engine.deck(d).setLoopActive(false);
        else if (cmd == "hotCue") {
            int i = msg.value("idx", 0);
            if (engine.deck(d).hasHotCue(i)) engine.deck(d).triggerHotCue(i);
            else engine.deck(d).setHotCue(i);
        }
        else if (cmd == "clearHotCue") engine.deck(d).clearHotCue(msg.value("idx", 0));
        else if (cmd == "slip")       engine.deck(d).setSlipMode(msg.value("on", false));
        else if (cmd == "brake")      engine.deck(d).brake();
        else if (cmd == "fader")      engine.strip(d).setFader(msg.value("val", 1.0f));
        else if (cmd == "crossfader") {
            curXf = msg.value("val", 0.5f);
            engine.setCrossfader(curXf);
            postVideoJson({{"type", "videoCtrl"}, {"xf", curXf}});
        }
        else if (cmd == "transition") {
            curTransition = msg.value("val", "fade");
            postVideoJson({{"type", "videoCtrl"}, {"transition", curTransition}});
        }
        else if (cmd == "blackout") {
            curBlackout = msg.value("on", false);
            postVideoJson({{"type", "videoCtrl"}, {"blackout", curBlackout}});
        }
        else if (cmd == "toggleVideoOut") {
            toggleVideoOut(msg.value("open", !videoOutVisible), msg.value("monitor", -2));
        }
        else if (cmd == "saveSession") {
            if (msg.contains("session") && msg["session"].is_object()) saveSessionDb(msg["session"]);
        }
        else if (cmd == "externalDrop") {
            std::string target = msg.value("target", "automix");
            json items = json::array();
            for (const auto& p : droppedFiles) {
                auto fp = utf8ToPath(p);
                std::error_code ec;
                if (std::filesystem::is_directory(fp, ec)) {
                    if (target == "browser") { sendDirListing(p); return; }
                    for (auto& e : std::filesystem::directory_iterator(fp, std::filesystem::directory_options::skip_permission_denied, ec)) {
                        if (e.is_regular_file(ec) && isMediaExt(e.path())) {
                            items.push_back({{"path", pathToUtf8(e.path())}, {"title", pathToUtf8(e.path().stem())}});
                        }
                    }
                } else if (std::filesystem::is_regular_file(fp, ec) && isMediaExt(fp)) {
                    items.push_back({{"path", p}, {"title", pathToUtf8(fp.stem())}});
                }
            }
            if (!items.empty()) {
                if (target == "deck") {
                    loadDeckAsync(d, items[0]["path"].get<std::string>());
                } else {
                    postJson({{"type", "externalFilesDropped"}, {"target", target}, {"items", items}});
                }
            }
        }
        else if (cmd == "saveSongs") {
            if (msg.contains("songs") && msg["songs"].is_array()) saveSongsDb(msg["songs"]);
        }
        else if (cmd == "upsertSong") {
            if (msg.contains("song") && msg["song"].is_object()) {
                auto songs = loadSongsDb();
                std::string sid = msg["song"].value("id", "");
                bool found = false;
                for (auto& s : songs) {
                    if (s.value("id", "") == sid) { s = msg["song"]; found = true; break; }
                }
                if (!found) songs.insert(songs.begin(), msg["song"]);
                saveSongsDb(songs);
            }
        }
        else if (cmd == "deleteSong") {
            std::string sid = msg.value("id", "");
            if (!sid.empty()) {
                auto songs = loadSongsDb();
                json filtered = json::array();
                for (auto& s : songs) if (s.value("id", "") != sid) filtered.push_back(std::move(s));
                saveSongsDb(filtered);
            }
        }
        else if (cmd == "pickSongFiles") {
            auto files = openMultiFilesDialogUtf8(hwnd, L"Lyrics Files (*.txt;*.lrc;*.json)\0*.txt;*.lrc;*.json\0All Files\0*.*\0");
            if (!files.empty()) {
                json arr = json::array();
                for (const auto& f : files) {
                    auto p = utf8ToPath(f);
                    std::ifstream in(p, std::ios::binary);
                    if (!in) continue;
                    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    // Strip UTF-8 BOM if present
                    if (content.size() >= 3 && (unsigned char)content[0] == 0xEF && (unsigned char)content[1] == 0xBB && (unsigned char)content[2] == 0xBF)
                        content.erase(0, 3);
                    arr.push_back({
                        {"name", pathToUtf8(p.stem())},
                        {"ext", pathToUtf8(p.extension())},
                        {"content", content}
                    });
                }
                if (!arr.empty()) postJson({{"type", "songsImported"}, {"files", arr}});
            }
        }
        else if (cmd == "saveImages") {
            if (msg.contains("images") && msg["images"].is_array()) saveImagesDb(msg["images"]);
        }
        else if (cmd == "saveBgCollections") {
            if (msg.contains("collections") && msg["collections"].is_array()) saveBgCollectionsDb(msg["collections"]);
        }
        else if (cmd == "pickBgMedia") {
            auto files = openMultiFilesDialogUtf8(hwnd, L"Images & Videos (*.jpg;*.png;*.webp;*.mp4;*.webm;*.mov)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif;*.mp4;*.webm;*.mov;*.m4v\0All Files\0*.*\0");
            if (!files.empty()) {
                json arr = json::array();
                for (const auto& f : files) {
                    auto p = utf8ToPath(f);
                    arr.push_back({{"path", f}, {"name", pathToUtf8(p.stem())}, {"kind", isVideoExt(p) ? "video" : "image"}});
                }
                postJson({{"type", "bgMediaPicked"}, {"items", arr}});
            }
        }
        else if (cmd == "pickImages") {
            auto files = openMultiFilesDialogUtf8(hwnd, L"Images (*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif\0All Files\0*.*\0");
            if (!files.empty()) {
                json arr = json::array();
                for (const auto& f : files) {
                    arr.push_back({{"path", f}, {"name", pathToUtf8(utf8ToPath(f).stem())}});
                }
                postJson({{"type", "imagesPicked"}, {"items", arr}});
            }
        }
        else if (cmd == "lyricsState") {
            if (msg.contains("state") && msg["state"].is_object()) {
                curLyricsState = msg["state"];
                postVideoJson({{"type", "lyricsState"}, {"state", curLyricsState}});
            }
        }
        else if (cmd == "pickBgImage") {
            auto p = openCustomDialogUtf8(hwnd, L"Images (*.jpg;*.png;*.webp;*.bmp)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp\0All Files\0*.*\0");
            if (!p.empty()) postJson({{"type", "bgPicked"}, {"kind", "image"}, {"path", p}});
        }
        else if (cmd == "pickBgVideo") {
            auto p = openCustomDialogUtf8(hwnd, L"Videos (*.mp4;*.webm;*.mov)\0*.mp4;*.webm;*.mov;*.m4v\0All Files\0*.*\0");
            if (!p.empty()) postJson({{"type", "bgPicked"}, {"kind", "video"}, {"path", p}});
        }
        else if (cmd == "xfCurve")    engine.setCrossfaderCurve(fdj::CrossfaderCurve(msg.value("val", 0)));
        else if (cmd == "eq") {
            int b = std::clamp(msg.value("band", 0), 0, 2);
            engine.strip(d).setEqDb(fdj::ChannelStrip::Band(b), msg.value("val", 0.0f));
        }
        else if (cmd == "stemsMode") {
            stemsMode = msg.value("on", false);
            engine.strip(0).setStemsMode(stemsMode);
            engine.strip(1).setStemsMode(stemsMode);
        }
        else if (cmd == "stem") {
            int b = msg.value("band", 0);
            float v = msg.value("val", 1.0f);
            if (b == 0) engine.strip(d).setStemVocal(v);
            else if (b == 1) engine.strip(d).setStemInstru(v);
            else engine.strip(d).setStemBeat(v);
        }
        else if (cmd == "filter")     engine.strip(d).setFilter(msg.value("val", 0.0f));
        else if (cmd == "flanger")    engine.fx(d).setFlanger(msg.value("val", 0.0f));
        else if (cmd == "echo")       engine.fx(d).setEcho(msg.value("val", 0.0f));
        else if (cmd == "cut")        engine.fx(d).setCut(msg.value("val", 0.0f));
        else if (cmd == "pfl")        engine.strip(d).setCue(msg.value("on", false));
        else if (cmd == "master")     engine.setMasterGain(msg.value("val", 0.85f));
        else if (cmd == "hpVol")      engine.setHeadphoneGain(msg.value("val", 0.8f));
        else if (cmd == "hpMix")      engine.setHeadphoneMix(msg.value("val", 0.5f));
        else if (cmd == "sampler")    engine.sampler().trigger(msg.value("pad", 0));
        else if (cmd == "samplerStop") engine.sampler().stopAll();
        else if (cmd == "sandbox")    engine.setSandbox(msg.value("on", false));
        else if (cmd == "record") {
            if (msg.value("on", false)) engine.recorder().start(msg.value("path", dataFile("recordings/session.wav")), fdj::Engine::kSampleRate);
            else engine.recorder().stop();
        }
        else if (cmd == "checkUpdate") {
            checkUpdatesAsync(false);
        }
        else if (cmd == "installUpdate") {
            std::string u = msg.value("url", pendingUpdateUrl);
            installUpdateAsync(u);
        }
        else if (cmd == "fetchB2Manifest") {
            std::string u = msg.value("url", "https://f005.backblazeb2.com/file/freedomdj/backgrounds_manifest.json");
            std::thread([this, u]() {
                std::string raw = fdj_updater::fetchUrlString(u);
                if (!raw.empty()) {
                    try {
                        auto j = json::parse(raw);
                        if (j.is_array()) queueUiMsg({{"type", "b2Manifest"}, {"collections", j}});
                    } catch (...) {}
                }
            }).detach();
        }
        else if (cmd == "applyAudio") {
            startAudio(msg.value("dev", 0), msg.value("buf", 256u), msg.value("split", false));
        }
        else if (cmd == "setRating") {
            std::string p = msg.value("path", "");
            if (!p.empty()) { library.upsert(p).rating = msg.value("rating", 0); library.save(); }
        }
        else if (cmd == "minimize") ShowWindow(hwnd, SW_MINIMIZE);
        else if (cmd == "maximize") ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        else if (cmd == "close")    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }

    void pushTelemetry() {
        pollLoads();
        if (!webview) return;

        // Drain any background-thread UI messages (e.g. GitHub auto-updater) safely on STA thread
        {
            std::vector<json> msgs;
            { std::lock_guard<std::mutex> lk(uiMsgMtx); if (!pendingUiMsgs.empty()) msgs.swap(pendingUiMsgs); }
            for (const auto& m : msgs) postJson(m);
        }

        for (int d = 0; d < 2; ++d) {
            float pk = engine.strip(d).peak();
            vuSmooth[d] = pk > vuSmooth[d] ? pk : vuSmooth[d] * 0.84f;
        }
        float mp = engine.masterPeak();
        masterVuSmooth = mp > masterVuSmooth ? mp : masterVuSmooth * 0.84f;

        json decksJ = json::array();
        for (int d = 0; d < 2; ++d) {
            auto& dk = engine.deck(d);
            json hcs = json::array();
            for (int i = 0; i < 4; ++i) hcs.push_back(dk.hasHotCue(i));
            decksJ.push_back({
                {"pos", dk.positionSeconds()},
                {"dur", dk.durationSeconds()},
                {"playing", dk.isPlaying()},
                {"bpm", dk.bpm() * dk.rate()},
                {"rate", dk.rate()},
                {"vu", vuSmooth[d]},
                {"phase", dk.beatPhase()},
                {"loop", dk.loopActive()},
                {"keyLock", dk.keyLock()},
                {"slip", dk.slipMode()},
                {"hotCues", hcs}
            });
        }
        json tickMsg = {
            {"type", "tick"},
            {"decks", decksJ},
            {"masterVu", masterVuSmooth},
            {"limGr", engine.limiterReduction()},
            {"sandbox", engine.isSandbox()},
            {"sbxPos", engine.sandboxPositionSeconds()},
            {"rec", engine.recorder().isRecording()},
            {"recSec", engine.recorder().recordedSeconds()}
        };
        postJson(tickMsg);
        if (videoOutVisible && videoWebview) postVideoJson({{"type", "tick"}, {"decks", decksJ}});
    }
};

Host* g_host = nullptr;

LRESULT CALLBACK VideoOutWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        if (g_host && g_host->videoController) {
            RECT rc{}; GetClientRect(hwnd, &rc);
            g_host->videoController->put_Bounds(rc);
        }
        return 0;
    case WM_CLOSE:
        // NEVER close the main Freedom DJ app when closing the Video Output window! Just hide it.
        if (g_host) g_host->toggleVideoOut(false);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        if (g_host && g_host->controller) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            g_host->controller->put_Bounds(rc);
        }
        return 0;
    case WM_TIMER:
        if (wParam == 1 && g_host) g_host->pushTelemetry();
        return 0;
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        POINT pt{}; DragQueryPoint(drop, &pt);
        RECT rc{}; GetClientRect(hwnd, &rc);
        int deck = (pt.x > (rc.right - rc.left) / 2) ? 1 : 0;
        wchar_t wp[MAX_PATH] = {};
        if (DragQueryFileW(drop, 0, wp, MAX_PATH) && g_host) {
            g_host->loadDeckAsync(deck, wideToUtf8(wp));
        }
        DragFinish(drop);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HICON appIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    WNDCLASSEXW wc{ sizeof(wc), CS_HREDRAW | CS_VREDRAW, WndProc, 0, 0, hInst, appIcon,
                    LoadCursor(nullptr, IDC_ARROW), CreateSolidBrush(RGB(18, 20, 24)), nullptr, L"FreedomDJWebClass", appIcon };
    RegisterClassExW(&wc);

    WNDCLASSEXW vwc{ sizeof(vwc), CS_HREDRAW | CS_VREDRAW, VideoOutWndProc, 0, 0, hInst, appIcon,
                     LoadCursor(nullptr, IDC_ARROW), CreateSolidBrush(RGB(0, 0, 0)), nullptr, L"FreedomDJVideoOutClass", appIcon };
    RegisterClassExW(&vwc);

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Freedom Studios", WS_OVERLAPPEDWINDOW,
                              60, 40, 1440, 860, nullptr, nullptr, hInst, nullptr);
    DragAcceptFiles(hwnd, TRUE);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    Host host;
    g_host = &host;
    host.hInst = hInst;
    host.hwnd = hwnd;
    host.initAppPaths();
    host.library.load(host.dataFile("freedomdj_library.tsv"));
    host.wasapiDevs = host.engine.listWasapiOutputs();
    host.asioDevs = fdj::AsioDevice::listDrivers();

    int defW = 0;
    for (int i = 0; i < int(host.wasapiDevs.size()); ++i)
        if (host.wasapiDevs[i].isDefault) { defW = i; break; }
    host.startAudio(defW, 128, false);

    std::error_code webEc;
    std::string webRoot = std::filesystem::exists(host.exeDir / "web", webEc)
        ? pathToUtf8(host.exeDir / "web")
        : "d:/freedomdj/web";
    host.server.start(webRoot);

    // Initialize WebView2 (uses built-in Edge GPU compositor + D3D11VA hardware video!)
    auto* envHandler = makeCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        [&host](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(hr) || !env) return hr;
            host.wvEnv = env;
            host.wvEnv->AddRef();
            auto* ctrlHandler = makeCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
                [&host](HRESULT hr2, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (FAILED(hr2) || !ctrl) return hr2;
                    host.controller = ctrl;
                    host.controller->AddRef();
                    host.controller->get_CoreWebView2(&host.webview);

                    ICoreWebView2Settings* settings = nullptr;
                    if (SUCCEEDED(host.webview->get_Settings(&settings)) && settings) {
                        settings->put_IsStatusBarEnabled(FALSE);
                        settings->put_AreDefaultContextMenusEnabled(FALSE);
                        settings->Release();
                    }

                    RECT rc{};
                    GetClientRect(host.hwnd, &rc);
                    host.controller->put_Bounds(rc);

                    EventRegistrationToken tok{};
                    auto* msgHandler = makeCallback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                        [&host](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                            std::vector<std::string> dropped;
                            ICoreWebView2WebMessageReceivedEventArgs2* args2 = nullptr;
                            if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args2))) && args2) {
                                ICoreWebView2ObjectCollectionView* objs = nullptr;
                                if (SUCCEEDED(args2->get_AdditionalObjects(&objs)) && objs) {
                                    UINT count = 0;
                                    objs->get_Count(&count);
                                    for (UINT i = 0; i < count; ++i) {
                                        IUnknown* unk = nullptr;
                                        if (SUCCEEDED(objs->GetValueAtIndex(i, &unk)) && unk) {
                                            ICoreWebView2File* f = nullptr;
                                            if (SUCCEEDED(unk->QueryInterface(IID_PPV_ARGS(&f))) && f) {
                                                LPWSTR fp = nullptr;
                                                if (SUCCEEDED(f->get_Path(&fp)) && fp) {
                                                    dropped.push_back(wideToUtf8(fp));
                                                    CoTaskMemFree(fp);
                                                }
                                                f->Release();
                                            }
                                            unk->Release();
                                        }
                                    }
                                    objs->Release();
                                }
                                args2->Release();
                            }
                            LPWSTR raw = nullptr;
                            if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                                host.handleMessage(wideToUtf8(raw), dropped);
                                CoTaskMemFree(raw);
                            }
                            return S_OK;
                        });
                    host.webview->add_WebMessageReceived(msgHandler, &tok);

                    std::wstring url = utf8ToWide(host.server.baseUrl() + "/index.html");
                    host.webview->Navigate(url.c_str());
                    host.prewarmVideoOutWindow(); // Pre-warm hidden HDMI TV window so clicking HDMI TV is instant!
                    SetTimer(host.hwnd, 1, 16, nullptr); // 60 FPS telemetry timer
                    return S_OK;
                });
            return env->CreateCoreWebView2Controller(host.hwnd, ctrlHandler);
        });

    std::wstring wv2Cache = utf8ToWide(knownFolderUtf8(FOLDERID_LocalAppData) + "\\FreedomDJ\\wv2_cache");
    CreateCoreWebView2EnvironmentWithOptions(nullptr, wv2Cache.c_str(), nullptr, envHandler);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    host.engine.stop();
    host.library.save();
    host.server.stop();
    if (host.videoWebview) host.videoWebview->Release();
    if (host.videoController) host.videoController->Release();
    if (host.videoHwnd) DestroyWindow(host.videoHwnd);
    if (host.webview) host.webview->Release();
    if (host.controller) host.controller->Release();
    if (host.wvEnv) host.wvEnv->Release();
    g_host = nullptr;
    CoUninitialize();
    return 0;
}
