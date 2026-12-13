// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include "ui/app.h"
#include "ui/widgets.h"

#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <shlobj.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <thread>

namespace fdj {

namespace {

constexpr unsigned kBufferSizes[] = {64, 128, 256, 512};
const char* kBufferLabels[] = {"64", "128", "256", "512"};
const char* kCurveLabels[]  = {"Const Power", "Linear", "Cut"};
const double kLoopBeats[]   = {0.5, 1.0, 2.0, 4.0, 8.0, 16.0};
const char*  kLoopLabels[]  = {"1/2", "1", "2", "4", "8", "16"};
const char*  kVideoTrans[]  = {"Fade", "Cut", "Wipe", "Slide", "Vertical Slide", "Doors", "Zoom", "Satellite", "Blinds", "Additive"};
const char*  kVisualModes[] = {"Spectrum Bars", "Neon Tunnel", "Pulse Rings"};
const char*  kVideoFx[]     = {"None", "Strobe", "Zoom Pulse", "Cinema Bars", "Neon Tint"};

// Freedom DJ hardware palette (cyan for Deck A, crimson for Deck B)
const ImU32  kDeckCol[2]    = { IM_COL32(22, 165, 224, 255), IM_COL32(215, 42, 58, 255) };
const ImU32  kDeckColHi[2]  = { IM_COL32(48, 198, 255, 255), IM_COL32(245, 72, 88, 255) };
const ImU32  kDeckColDim[2] = { IM_COL32(14, 96, 134, 190),  IM_COL32(138, 28, 38, 190) };
const ImVec4 kDeckVec4[2]   = { ImVec4(0.10f, 0.68f, 0.92f, 1.f), ImVec4(0.86f, 0.18f, 0.25f, 1.f) };

const ImU32 kPadCols[4] = {
    IM_COL32(22, 165, 224, 255),
    IM_COL32(235, 145, 30, 255),
    IM_COL32(40, 195, 105, 255),
    IM_COL32(215, 42, 58, 255)
};

bool isMediaFile(const std::filesystem::path& p) {
    auto ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".wav" || ext == ".mp3" || ext == ".flac" ||
           ext == ".mp4" || ext == ".mov" || ext == ".m4v" || ext == ".wmv" ||
           ext == ".m4a" || ext == ".aac" || ext == ".mkv";
}

bool isVideoExt(const std::filesystem::path& p) {
    auto ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".mp4" || ext == ".mov" || ext == ".m4v" || ext == ".wmv" || ext == ".mkv";
}

std::string formatTime(double sec) {
    if (sec < 0) sec = 0;
    int m = int(sec) / 60;
    int s = int(sec) % 60;
    int tenth = int((sec - std::floor(sec)) * 10.0);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%02d.%d", m, s, tenth);
    return buf;
}

std::string openAudioFileDialog(HWND owner) {
    char file[MAX_PATH] = {};
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = "Audio & Video (*.mp3;*.wav;*.flac;*.mp4;*.mov;*.m4a;*.wmv)\0*.mp3;*.wav;*.flac;*.mp4;*.mov;*.m4v;*.m4a;*.aac;*.wmv;*.mkv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) return std::string(file);
    return {};
}

std::filesystem::path knownDir(REFKNOWNFOLDERID id, const char* fallback) {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path) {
        std::filesystem::path p(path);
        CoTaskMemFree(path);
        if (std::filesystem::exists(p)) return p;
    }
    return std::filesystem::path(fallback);
}

bool containsCI(const std::string& hay, const char* needle) {
    if (!needle || !needle[0]) return true;
    std::string h = hay, n = needle;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

std::vector<LyricLine> loadLrcForTrack(const std::string& trackPath) {
    std::vector<LyricLine> out;
    auto lrcPath = std::filesystem::path(trackPath);
    lrcPath.replace_extension(".lrc");
    std::ifstream in(lrcPath);
    if (!in) return out;
    std::string line;
    while (std::getline(in, line)) {
        // Parse [mm:ss.xx] text
        size_t lb = line.find('['), rb = line.find(']');
        if (lb == std::string::npos || rb == std::string::npos || rb <= lb + 4) continue;
        int mm = 0; double ss = 0.0;
        if (std::sscanf(line.c_str() + lb + 1, "%d:%lf", &mm, &ss) == 2) {
            std::string txt = line.substr(rb + 1);
            while (!txt.empty() && (txt.front() == ' ' || txt.front() == '\t')) txt.erase(txt.begin());
            if (!txt.empty()) out.push_back({mm * 60.0 + ss, txt});
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.timeSec < b.timeSec; });
    return out;
}

} // namespace

App::App() = default;
App::~App() { shutdown(); }

bool App::init(void* hwnd, ID3D11Device* d3dDev, ID3D11DeviceContext* d3dCtx) {
    hwnd_ = hwnd;
    d3dDev_ = d3dDev;
    d3dCtx_ = d3dCtx;
    applyTheme();
    library_.load("d:/freedomdj/freedomdj_library.tsv");
    engine_.strip(0).setStemsMode(stemsMode_);
    engine_.strip(1).setStemsMode(stemsMode_);

    asioDrivers_ = AsioDevice::listDrivers();
    wasapiOutputs_ = engine_.listWasapiOutputs();
    // Enumerate connected MIDI controllers
    UINT nMidi = midiInGetNumDevs();
    for (UINT i = 0; i < nMidi; ++i) {
        MIDIINCAPSA caps{};
        if (midiInGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
            midiControllers_.emplace_back(caps.szPname);
    }

    // Default to system default WASAPI device
    selectedDevice_ = 0;
    for (int i = 0; i < int(wasapiOutputs_.size()); ++i) {
        if (wasapiOutputs_[i].isDefault) { selectedDevice_ = i; break; }
    }
    hardwareMode_ = 0;
    outputMode_ = 0;
    bufferSizeIdx_ = 2;
    startAudioBackend();

    // Enumerate logical drives (C:\, D:\, ...)
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (mask & (1u << i)) {
            char d[4] = { char('A' + i), ':', '\\', 0 };
            drives_.emplace_back(d);
        }
    }

    currentDir_ = knownDir(FOLDERID_Music, "d:/freedomdj/tests/data");
    scanFolder(currentDir_);
    if (dirEntries_.empty() && std::filesystem::exists("d:/freedomdj/tests/data")) {
        scanFolder("d:/freedomdj/tests/data");
    }

    // Preload test tracks so the waveforms and decks are immediately alive
    if (std::filesystem::exists("d:/freedomdj/tests/data/test120.wav"))
        startLoadAsync(0, "d:/freedomdj/tests/data/test120.wav");
    if (std::filesystem::exists("d:/freedomdj/tests/data/test128.wav"))
        startLoadAsync(1, "d:/freedomdj/tests/data/test128.wav");

    return true;
}

void App::shutdown() {
    library_.save();
    videos_[0].close();
    videos_[1].close();
    engine_.stop();
}

void App::applyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 2.0f;
    s.FrameRounding = 3.0f;
    s.GrabRounding = 2.0f;
    s.ScrollbarRounding = 3.0f;
    s.WindowPadding = ImVec2(0, 0);
    s.FramePadding = ImVec2(6, 4);
    s.ItemSpacing = ImVec2(6, 4);
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.11f, 0.12f, 0.13f, 1.00f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.18f, 0.19f, 0.21f, 1.00f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.14f, 0.15f, 0.17f, 0.98f);
    c[ImGuiCol_Border]           = ImVec4(0.08f, 0.09f, 0.10f, 1.00f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.16f, 0.17f, 0.20f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.20f, 0.22f, 0.26f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.21f, 0.22f, 0.25f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.28f, 0.30f, 0.34f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.32f, 0.35f, 0.40f, 1.00f);
    c[ImGuiCol_Header]           = ImVec4(0.20f, 0.22f, 0.26f, 1.00f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(0.25f, 0.28f, 0.33f, 1.00f);
    c[ImGuiCol_HeaderActive]     = ImVec4(0.10f, 0.58f, 0.80f, 1.00f);
    c[ImGuiCol_TableHeaderBg]    = ImVec4(0.19f, 0.20f, 0.22f, 1.00f);
    c[ImGuiCol_TableRowBg]       = ImVec4(0.07f, 0.08f, 0.09f, 1.00f);
    c[ImGuiCol_TableRowBgAlt]    = ImVec4(0.09f, 0.10f, 0.11f, 1.00f);
    c[ImGuiCol_Text]             = ImVec4(0.88f, 0.90f, 0.93f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.50f, 0.53f, 0.58f, 1.00f);
}

void App::startAudioBackend() {
    engine_.stop();
    unsigned buf = kBufferSizes[bufferSizeIdx_];
    bool monoSplit = (hardwareMode_ == 2);
    int nWasapi = int(wasapiOutputs_.size());

    if (selectedDevice_ < nWasapi) {
        audioOk_ = engine_.start(buf, selectedDevice_, monoSplit);
        if (audioOk_) {
            char msg[192];
            std::snprintf(msg, sizeof(msg), "%s (WASAPI) | 48k %ufr (%.1fms)%s",
                          engine_.activeWasapiName().c_str(), buf, 1000.0 * buf / 48000.0,
                          monoSplit ? " [SPLIT]" : "");
            audioStatus_ = msg;
        } else {
            audioStatus_ = "WASAPI failed to start";
        }
    } else {
        int asioIdx = selectedDevice_ - nWasapi;
        if (asioIdx >= 0 && asioIdx < int(asioDrivers_.size())) {
            audioOk_ = engine_.startAsio(asioDrivers_[asioIdx], buf, monoSplit);
            if (audioOk_) {
                const auto& info = engine_.asioInfo();
                char msg[192];
                std::snprintf(msg, sizeof(msg), "%s (ASIO) | %uk %.1fms%s",
                              info.driver.c_str(), info.sampleRate / 1000, info.outputLatencyMs,
                              monoSplit ? " [SPLIT]" : "");
                audioStatus_ = msg;
            } else {
                audioStatus_ = "ASIO error: " + engine_.asioInfo().error;
            }
        }
    }
}

void App::startLoadAsync(int deckIdx, const std::string& path) {
    if (deckIdx < 0 || deckIdx > 1) return;
    decks_[deckIdx].loading = true;
    decks_[deckIdx].title = "Loading " + std::filesystem::path(path).filename().string() + "...";
    std::thread([this, deckIdx, path]() {
        PendingLoad res;
        res.deck = deckIdx;
        res.path = path;
        res.track = loadTrack(path, Engine::kSampleRate);
        if (!res.track) res.error = "Cannot decode: " + path;
        else            res.analysis = analyzeTrack(*res.track, 2048);
        std::lock_guard<std::mutex> lk(loadMtx_);
        completedLoads_.push_back(std::move(res));
    }).detach();
}

void App::applyMuteRegionsToDeck(int d, const std::string& path) {
    engine_.deck(d).clearMuteRegions();
    if (const TrackMeta* m = library_.find(path)) {
        for (int i = 0; i < int(m->muteRegions.size()) && i < Deck::kMaxMutes; ++i)
            engine_.deck(d).setMuteRegion(i, m->muteRegions[i].startSec, m->muteRegions[i].endSec);
    }
}

void App::startBatchAnalyze(const std::vector<std::string>& paths) {
    if (paths.empty() || batchRunning_.exchange(true)) return;
    batchDone_.store(0);
    batchTotal_.store(int(paths.size()));
    std::thread([this, paths]() {
        for (const auto& p : paths) {
            auto t = loadTrack(p, Engine::kSampleRate);
            if (t) {
                auto an = analyzeTrack(*t, 512);
                TrackMeta m;
                m.path = p;
                m.bpm = an.bpm;
                m.firstBeatSec = an.firstBeatSec;
                m.durationSec = t->seconds();
                m.key = an.key;
                m.camelot = an.camelot;
                std::lock_guard<std::mutex> lk(batchMtx_);
                batchResults_.push_back(std::move(m));
            }
            batchDone_.fetch_add(1);
        }
        batchRunning_.store(false);
    }).detach();
}

void App::pollBatchAnalyze() {
    std::vector<TrackMeta> ready;
    {
        std::lock_guard<std::mutex> lk(batchMtx_);
        if (batchResults_.empty()) return;
        ready.swap(batchResults_);
    }
    for (const auto& r : ready) {
        auto& m = library_.upsert(r.path);
        m.bpm = r.bpm; m.firstBeatSec = r.firstBeatSec; m.durationSec = r.durationSec;
        if (!r.key.empty()) { m.key = r.key; m.camelot = r.camelot; }
    }
    library_.save();
}

void App::pollPendingLoads() {
    std::vector<PendingLoad> ready;
    {
        std::lock_guard<std::mutex> lk(loadMtx_);
        if (completedLoads_.empty()) return;
        ready.swap(completedLoads_);
    }
    for (auto& r : ready) {
        auto& ui = decks_[r.deck];
        ui.loading = false;
        if (!r.track) {
            ui.title.clear();
            statusBanner_ = r.error;
            continue;
        }
        ui.path = r.path;
        ui.title = std::filesystem::path(r.path).stem().string();
        ui.analysis = std::move(r.analysis);
        ui.lyrics = loadLrcForTrack(r.path);
        ui.pitchPct = 0.0f;
        engine_.deck(r.deck).load(std::move(r.track));
        engine_.deck(r.deck).setRate(1.0);
        engine_.deck(r.deck).setKeyLock(ui.keyLock);
        engine_.deck(r.deck).setKeyShift(ui.keyShift);
        if (ui.analysis.bpm > 0)
            engine_.deck(r.deck).setGrid(ui.analysis.bpm, ui.analysis.firstBeatSec);
        // Save analyzed BPM / Key / Duration into persistent Library DB + History
        auto& meta = library_.upsert(r.path);
        meta.bpm = ui.analysis.bpm;
        meta.firstBeatSec = ui.analysis.firstBeatSec;
        meta.durationSec = engine_.deck(r.deck).durationSeconds();
        if (!ui.analysis.key.empty()) { meta.key = ui.analysis.key; meta.camelot = ui.analysis.camelot; }
        library_.recordPlayed(r.path);
        applyMuteRegionsToDeck(r.deck, r.path);

        if (isVideoExt(r.path)) {
            videos_[r.deck].open(r.path);
        } else {
            videos_[r.deck].close();
        }
    }
}

void App::onDropFile(const std::string& path, bool rightHalf) {
    if (isMediaFile(path)) startLoadAsync(rightHalf ? 1 : 0, path);
}

void App::scanFolder(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return;
    if (!currentDir_.empty() && currentDir_ != dir) {
        folderHistory_.push_back(currentDir_);
        if (folderHistory_.size() > 30) folderHistory_.erase(folderHistory_.begin());
    }
    dirEntries_.clear();
    currentDir_ = dir;

    std::vector<std::filesystem::directory_entry> dirs, files;
    for (auto& e : std::filesystem::directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (e.is_directory(ec)) dirs.push_back(e);
        else if (e.is_regular_file(ec) && isMediaFile(e.path())) files.push_back(e);
    }
    auto byName = [](const auto& a, const auto& b) {
        return a.path().filename().string() < b.path().filename().string();
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    dirEntries_.insert(dirEntries_.end(), dirs.begin(), dirs.end());
    dirEntries_.insert(dirEntries_.end(), files.begin(), files.end());
}

void App::handleShortcuts() {
    if (ImGui::GetIO().WantTextInput) return;

    auto deckKeys = [&](int d, ImGuiKey kPlay, ImGuiKey kCue, ImGuiKey kStop, ImGuiKey kLoop,
                        ImGuiKey kHalf, ImGuiKey kDbl, ImGuiKey kSync, ImGuiKey kNudgeL, ImGuiKey kNudgeR,
                        ImGuiKey kPitchM, ImGuiKey kPitchP, ImGuiKey kPitch0,
                        ImGuiKey p1, ImGuiKey p2, ImGuiKey p3, ImGuiKey p4) {
        auto& dk = engine_.deck(d);
        auto& ui = decks_[d];
        if (ImGui::IsKeyPressed(kPlay, false)) dk.togglePlay();
        if (ImGui::IsKeyPressed(kCue, false))  dk.cue();
        if (ImGui::IsKeyPressed(kStop, false)) dk.pause();
        if (ImGui::IsKeyPressed(kLoop, false)) {
            if (dk.loopActive()) dk.setLoopActive(false);
            else                 dk.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        if (ImGui::IsKeyPressed(kHalf, false)) {
            ui.loopIdx = std::max(0, ui.loopIdx - 1);
            if (dk.loopActive()) dk.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        if (ImGui::IsKeyPressed(kDbl, false)) {
            ui.loopIdx = std::min(5, ui.loopIdx + 1);
            if (dk.loopActive()) dk.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        if (ImGui::IsKeyPressed(kSync, false)) {
            if (engine_.sync(d)) ui.pitchPct = float((dk.rate() - 1.0) * 100.0);
        }
        if (ImGui::IsKeyPressed(kNudgeL, true)) dk.nudgeBeats(-0.125);
        if (ImGui::IsKeyPressed(kNudgeR, true)) dk.nudgeBeats(0.125);
        if (ImGui::IsKeyPressed(kPitchM, true)) {
            ui.pitchPct = std::clamp(ui.pitchPct - 0.5f, -ui.pitchRange, ui.pitchRange);
            dk.setRate(1.0 + ui.pitchPct / 100.0);
        }
        if (ImGui::IsKeyPressed(kPitchP, true)) {
            ui.pitchPct = std::clamp(ui.pitchPct + 0.5f, -ui.pitchRange, ui.pitchRange);
            dk.setRate(1.0 + ui.pitchPct / 100.0);
        }
        if (ImGui::IsKeyPressed(kPitch0, false)) { ui.pitchPct = 0.0f; dk.setRate(1.0); }

        ImGuiKey pads[4] = {p1, p2, p3, p4};
        for (int i = 0; i < 4; ++i) {
            if (ImGui::IsKeyPressed(pads[i], false)) {
                if (ui.padMode == 3) engine_.sampler().trigger(d * 4 + i);
                else if (dk.hasHotCue(i)) dk.triggerHotCue(i);
                else dk.setHotCue(i);
            }
        }
    };

    deckKeys(0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6,
             ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_T, ImGuiKey_Y,
             ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_F);
    deckKeys(1, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9, ImGuiKey_0, ImGuiKey_Minus, ImGuiKey_Equal,
             ImGuiKey_U, ImGuiKey_I, ImGuiKey_O, ImGuiKey_P, ImGuiKey_LeftBracket, ImGuiKey_RightBracket,
             ImGuiKey_J, ImGuiKey_K, ImGuiKey_L, ImGuiKey_Semicolon);

    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true)) {
        crossfader_ = std::clamp(crossfader_ - 0.04f, 0.0f, 1.0f);
        engine_.setCrossfader(crossfader_);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) {
        crossfader_ = std::clamp(crossfader_ + 0.04f, 0.0f, 1.0f);
        engine_.setCrossfader(crossfader_);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        if (!engine_.deck(0).isPlaying() && !engine_.deck(1).isPlaying()) {
            if (engine_.deck(0).track()) engine_.deck(0).play();
            else if (engine_.deck(1).track()) engine_.deck(1).play();
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) triggerAutomixNow();
}

void App::triggerAutomixNow() {
    int active = (crossfader_ < 0.5f) ? 0 : 1;
    int next = 1 - active;
    if (!engine_.deck(next).track() && !sidelist_.empty()) {
        auto p = sidelist_.front();
        sidelist_.erase(sidelist_.begin());
        startLoadAsync(next, p.string());
        return;
    }
    if (!engine_.deck(next).track()) return;
    if (!engine_.deck(next).isPlaying()) {
        engine_.sync(next);
        decks_[next].pitchPct = float((engine_.deck(next).rate() - 1.0) * 100.0);
        engine_.deck(next).play();
    }
    automixFromDeck_ = active;
    automixFading_ = true;
    automixElapsed_ = 0.0f;
}

void App::updateAutomix(float dt) {
    if (automixFading_) {
        automixElapsed_ += dt;
        float t = std::clamp(automixElapsed_ / std::max(1.0f, automixFadeSec_), 0.0f, 1.0f);
        crossfader_ = (automixFromDeck_ == 0) ? t : (1.0f - t);
        engine_.setCrossfader(crossfader_);
        if (t >= 1.0f) {
            automixFading_ = false;
            engine_.deck(automixFromDeck_).pause();
            if (!sidelist_.empty()) {
                auto p = sidelist_.front();
                sidelist_.erase(sidelist_.begin());
                startLoadAsync(automixFromDeck_, p.string());
            }
        }
        return;
    }
    if (!automixOn_) return;

    int active = (crossfader_ < 0.5f) ? 0 : 1;
    int next = 1 - active;
    auto& dkA = engine_.deck(active);
    if (!dkA.isPlaying()) {
        if (dkA.track()) dkA.play();
        else if (!sidelist_.empty()) {
            auto p = sidelist_.front(); sidelist_.erase(sidelist_.begin());
            startLoadAsync(active, p.string());
        }
        return;
    }
    if (!engine_.deck(next).track() && !decks_[next].loading && !sidelist_.empty()) {
        auto p = sidelist_.front(); sidelist_.erase(sidelist_.begin());
        startLoadAsync(next, p.string());
    }
    double rem = dkA.durationSeconds() - dkA.positionSeconds();
    if (rem > 0.0 && rem <= double(automixFadeSec_) + 0.5 && engine_.deck(next).track()) {
        triggerAutomixNow();
    }
}

void App::runScheduledAction(const ScheduledEvent& ev) {
    switch (ev.action) {
    case 0: engine_.sampler().trigger(std::clamp(ev.paramInt, 0, Sampler::kPads - 1)); break;
    case 1: triggerAutomixNow(); break;
    case 2: automixOn_ = true; break;
    case 3:
        if (!ev.paramStr.empty()) {
            std::snprintf(shoutText_, sizeof(shoutText_), "%s", ev.paramStr.c_str());
            generateShoutOutAsync(true, false);
        }
        break;
    case 4:
        videoOverlayText_ = ev.paramStr;
        videoOverlayTimer_ = 8.0f;
        break;
    }
}

void App::updateScheduler(float dt) {
    if (videoOverlayTimer_ > 0.0f) {
        videoOverlayTimer_ -= dt;
        if (videoOverlayTimer_ <= 0.0f) videoOverlayText_.clear();
    }
    if (!schedulerRunning_) return;
    schedulerClock_ += dt;
    bool anyPending = false;
    for (auto& ev : events_) {
        if (!ev.fired) {
            if (schedulerClock_ >= ev.triggerInSec) {
                ev.fired = true;
                runScheduledAction(ev);
            } else {
                anyPending = true;
            }
        }
    }
    if (!anyPending) schedulerRunning_ = false;
}

void App::generateShoutOutAsync(bool playAfter, bool pflOnly) {
    if (shoutGenerating_.exchange(true)) return;
    shoutStatus_ = "Generating voice...";
    std::string text = shoutText_;
    int rate = shoutRate_;
    float vol = shoutVol_;
    std::thread([this, text, rate, vol, playAfter, pflOnly]() {
        // Escape single quotes for PowerShell System.Speech TTS
        std::string esc;
        for (char c : text) {
            if (c == '\'') esc += "''";
            else if (c != '\r' && c != '\n') esc += c;
        }
        std::string wavPath = "d:/freedomdj/shoutout.wav";
        std::string cmd = "powershell -NoProfile -WindowStyle Hidden -Command \""
                          "Add-Type -AssemblyName System.Speech; "
                          "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer; "
                          "$s.Rate = " + std::to_string(rate) + "; "
                          "$s.SetOutputToWaveFile('" + wavPath + "'); "
                          "$s.Speak('" + esc + "'); $s.Dispose()\"";
        int rc = std::system(cmd.c_str());
        if (rc == 0 && std::filesystem::exists(wavPath)) {
            shoutReady_ = true;
            shoutStatus_ = "Ready!";
            if (playAfter) engine_.playAnnouncement(wavPath, pflOnly, vol);
        } else {
            shoutStatus_ = "TTS failed";
        }
        shoutGenerating_.store(false);
    }).detach();
}

void App::render(float width, float height) {
    pollPendingLoads();
    pollBatchAnalyze();
    handleShortcuts();
    float dt = ImGui::GetIO().DeltaTime;
    updateAutomix(dt);
    updateScheduler(dt);

    for (int d = 0; d < 2; ++d) {
        float pk = engine_.strip(d).peak();
        decks_[d].vuSmooth = pk > decks_[d].vuSmooth ? pk : decks_[d].vuSmooth * 0.86f;
        videos_[d].setTime(engine_.deck(d).positionSeconds(), engine_.deck(d).isPlaying());
        videoSrvs_[d] = videos_[d].updateAndGetTexture(d3dDev_, d3dCtx_);
    }
    float mp = engine_.masterPeak();
    masterVuSmooth_ = mp > masterVuSmooth_ ? mp : masterVuSmooth_ * 0.86f;

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar;
    ImGui::Begin("FreedomDJRoot", nullptr, flags);

    const float topH = 34.0f;
    const float waveH = std::clamp(height * 0.135f, 92.0f, 124.0f);
    const float deckAreaH = std::clamp(height * 0.415f, 305.0f, 370.0f);
    const float browserH = std::max(140.0f, height - topH - waveH - deckAreaH);

    drawTopBar(width);
    drawScrollingWaveforms(width, waveH);

    // Symmetrical Deck A | Unified Center Mixer | Deck B
    const float mixerW = std::clamp(width * 0.225f, 276.0f, 330.0f);
    const float deckW = (width - mixerW) * 0.5f;

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    drawDeck(0, deckW, deckAreaH);
    ImGui::SameLine();
    drawCenterMixer(mixerW, deckAreaH);
    ImGui::SameLine();
    drawDeck(1, deckW, deckAreaH);
    ImGui::PopStyleVar();

    drawBrowser(width, browserH);
    drawSettingsPopup();
    drawBpmEditorPopup();
    drawShoutOutPopup();
    drawEventSchedulerPopup();
    drawTrackCleanerPopup();
    drawPadsEditorPopup();
    drawLyricsEditorPopup();
    drawVideoEditorPopup();

    // Smart Video Crossfader: if only one deck is playing, show it 100% cleanly (never overlap a paused deck!).
    auto effectiveVideoXf = [&]() -> float {
        bool pA = engine_.deck(0).isPlaying() && videoSrvs_[0] != nullptr;
        bool pB = engine_.deck(1).isPlaying() && videoSrvs_[1] != nullptr;
        if (pA && !pB && crossfader_ < 0.95f) return 0.0f;
        if (pB && !pA && crossfader_ > 0.05f) return 1.0f;
        return crossfader_;
    };

    if (showVideoOut_) {
        ImGui::SetNextWindowSize(ImVec2(800, 460), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Freedom DJ - Video Output", &showVideoOut_, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImVec2 avail = ImGui::GetContentRegionAvail();
            ImVec2 p1(p0.x + avail.x, p0.y + avail.y);
            ui::RenderVideoTransition(ImGui::GetWindowDrawList(), p0, p1,
                                      reinterpret_cast<ImTextureID>(videoSrvs_[0]),
                                      reinterpret_cast<ImTextureID>(videoSrvs_[1]),
                                      effectiveVideoXf(), videoTransition_,
                                      masterVuSmooth_, float(ImGui::GetTime()), visualMode_, videoFx_);
            // Show timed overlay, persistent Video Editor banner, or live synced lyrics on Video Out!
            std::string activeOverlay = !videoOverlayText_.empty() ? videoOverlayText_
                                      : (vidBannerOn_ && vidBannerBuf_[0] ? std::string(vidBannerBuf_) : "");
            if (activeOverlay.empty() && showLyrics_) {
                int ld = (crossfader_ < 0.5f) ? 0 : 1;
                double lpos = engine_.deck(ld).positionSeconds();
                for (int i = int(decks_[ld].lyrics.size()) - 1; i >= 0; --i) {
                    if (decks_[ld].lyrics[i].timeSec <= lpos && lpos - decks_[ld].lyrics[i].timeSec < 6.0) {
                        activeOverlay = decks_[ld].lyrics[i].text;
                        break;
                    }
                }
            }
            if (!activeOverlay.empty()) {
                ImDrawList* vdl = ImGui::GetWindowDrawList();
                ImVec2 ts = ImGui::CalcTextSize(activeOverlay.c_str());
                float by = (vidBannerPos_ == 0) ? p0.y : (vidBannerPos_ == 1 ? (p0.y + p1.y) * 0.5f - 22.0f : p1.y - 44.0f);
                vdl->AddRectFilled(ImVec2(p0.x, by), ImVec2(p1.x, by + 44.0f), IM_COL32(0, 0, 0, 175));
                vdl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, by + 14.0f), IM_COL32(255, 255, 255, 255), activeOverlay.c_str());
            }
            ImGui::Dummy(avail);
        }
        ImGui::End();
    }

    ImGui::End();
}

void App::drawTopBar(float width) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.16f, 0.18f, 1.0f));
    ImGui::BeginChild("TopBar", ImVec2(width, 34), false, ImGuiWindowFlags_NoScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos();

    // Sleek Freedom DJ Pro typographic wordmark (matching the mockup!)
    dl->AddText(ImVec2(wp.x + 12, wp.y + 9), IM_COL32(240, 244, 250, 255), "FREEDOM");
    dl->AddText(ImVec2(wp.x + 82, wp.y + 9), IM_COL32(145, 152, 165, 255), "DJ");

    ImGui::SetCursorPos(ImVec2(114, 6));
    ImGui::SetNextItemWidth(104);
    const char* layouts[] = {"PRO DECK", "STARTER", "ESSENTIALS", "PERFORMANCE"};
    ImGui::Combo("##layout", &layoutMode_, layouts, 4);

    ImGui::SameLine(0, 8);
    ImGui::TextDisabled("AUDIO: 48.0kHz");

    // SANDBOX, SHOUTOUT, EVENT SCHEDULER
    ImGui::SameLine(0, 8);
    bool sbx = engine_.isSandbox();
    if (ui::HardwareButton("##sbx", sbx ? "SANDBOX ON" : "SANDBOX", ImVec2(sbx ? 86.f : 66.f, 22), sbx,
                           IM_COL32(225, 145, 20, 255), IM_COL32(15, 16, 20, 255))) {
        engine_.setSandbox(!sbx);
    }
    if (sbx) {
        ImGui::SameLine(0, 4);
        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.25f, 1.0f), "%s", formatTime(engine_.sandboxPositionSeconds()).c_str());
    }
    ImGui::SameLine(0, 4);
    if (ui::HardwareButton("##shout", "SHOUT", ImVec2(50, 22), engine_.isAnnouncementPlaying(), IM_COL32(22, 165, 224, 255))) {
        openShoutOut_ = true;
    }
    ImGui::SameLine(0, 4);
    if (ui::HardwareButton("##sched", "SCHED", ImVec2(50, 22), schedulerRunning_, IM_COL32(40, 195, 105, 255))) {
        openScheduler_ = true;
    }
    if (engine_.recorder().isRecording()) {
        ImGui::SameLine(0, 8);
        ImGui::TextColored(ImVec4(1.0f, 0.22f, 0.25f, 1.0f), "REC %s", formatTime(engine_.recorder().recordedSeconds()).c_str());
    }

    // Center Beat Keeper (4-beat bar) + Phrase Indicator (16-beat bar in Pro!)
    float midX = wp.x + width * 0.5f;
    for (int d = 0; d < 2; ++d) {
        double bpm = engine_.deck(d).bpm();
        int totalBeats = (bpm > 0) ? int(std::floor((engine_.deck(d).positionSeconds() - engine_.deck(d).firstBeatSec()) * bpm / 60.0)) : -1;
        int curBeat = (totalBeats >= 0) ? (totalBeats & 3) : -1;
        int curPhrase = (totalBeats >= 0) ? ((totalBeats / 4) & 3) : -1;
        for (int b = 0; b < 4; ++b) {
            float bx = midX - 42.0f + b * 22.0f;
            float by = wp.y + (d == 0 ? 7.0f : 19.0f);
            bool lit = (b == curBeat && engine_.deck(d).isPlaying());
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 18, by + 8),
                              lit ? kDeckColHi[d] : IM_COL32(20, 22, 26, 255), 2.0f);
        }
        if (layoutMode_ >= 2) { // 16-beat phrase dots to the right of beat keeper
            for (int p = 0; p < 4; ++p) {
                float px = midX + 52.0f + p * 9.0f;
                float py = wp.y + (d == 0 ? 11.0f : 23.0f);
                bool plit = (p == curPhrase && engine_.deck(d).isPlaying());
                dl->AddCircleFilled(ImVec2(px, py), 3.0f, plit ? kDeckColHi[d] : IM_COL32(36, 40, 48, 255), 8);
            }
        }
    }

    // Right side: System Clock + Master slider + Settings
    std::time_t nowT = std::time(nullptr);
    std::tm tmNow{};
    localtime_s(&tmNow, &nowT);
    char clkBuf[16];
    std::snprintf(clkBuf, sizeof(clkBuf), "%02d:%02d:%02d", tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec);

    ImGui::SetCursorPos(ImVec2(width - 262, 7));
    ImGui::TextDisabled("%s", clkBuf);

    ImGui::SetCursorPos(ImVec2(width - 190, 6));
    ImGui::SetNextItemWidth(104);
    if (ImGui::SliderFloat("##topmaster", &masterGain_, 0.f, 1.25f, "VOL %.0f%%")) {
        engine_.setMasterGain(masterGain_);
    }
    ImGui::SameLine(0, 8);
    if (ui::HardwareButton("##gear", "SETTINGS", ImVec2(66, 22), openSettings_, IM_COL32(22, 165, 224, 255))) {
        openSettings_ = true;
    }

    // Bottom divider line
    dl->AddLine(ImVec2(wp.x, wp.y + 33), ImVec2(wp.x + width, wp.y + 33), IM_COL32(10, 11, 13, 255));
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::drawScrollingWaveforms(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.03f, 0.035f, 0.045f, 1.0f));
    ImGui::BeginChild("ScrollWave", ImVec2(width, height), false, ImGuiWindowFlags_NoScrollbar);
    ImVec2 p0 = ImGui::GetWindowPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float midX = p0.x + width * 0.5f;
    const float halfH = height * 0.5f;

    // Subtle horizontal separator between Deck A (top) and Deck B (bottom)
    dl->AddLine(ImVec2(p0.x, p0.y + halfH), ImVec2(p1.x, p0.y + halfH), IM_COL32(25, 28, 34, 255));

    const double winSec = double(waveZoomSec_);
    for (int d = 0; d < 2; ++d) {
        const auto& ui = decks_[d];
        auto& deck = engine_.deck(d);
        const double dur = deck.durationSeconds();
        const double pos = deck.positionSeconds();
        const float stripTop = p0.y + (d == 0 ? 4.0f : halfH + 2.0f);
        const float stripH = halfH - 6.0f;
        const float stripMid = stripTop + stripH * 0.5f;
        const float ampH = stripH * 0.45f;

        if (dur <= 0.0 || ui.analysis.waveform.empty()) continue;

        const double tStart = pos - winSec * 0.5;
        const double tEnd   = pos + winSec * 0.5;
        const auto& wf = ui.analysis.waveform;
        const int nBins = int(wf.size());
        auto timeToX = [&](double t) { return p0.x + float((t - tStart) / winSec) * width; };

        // Active loop band
        if (deck.loopActive()) {
            float lx0 = std::clamp(timeToX(deck.loopInSeconds()), p0.x, p1.x);
            float lx1 = std::clamp(timeToX(deck.loopOutSeconds()), p0.x, p1.x);
            if (lx1 > lx0) dl->AddRectFilled(ImVec2(lx0, stripTop), ImVec2(lx1, stripTop + stripH), IM_COL32(255, 210, 40, 42));
        }

        // Waveform ribbon (dense solid look like VirtualDJ)
        for (int x = 0; x < int(width); x += 2) {
            double t = tStart + (double(x) / width) * winSec;
            if (t < 0 || t >= dur) continue;
            int bin = std::clamp(int((t / dur) * nBins), 0, nBins - 1);
            float pk = std::max(std::fabs(wf[bin].min), std::fabs(wf[bin].max));
            float h = std::max(1.5f, pk * ampH);
            dl->AddLine(ImVec2(p0.x + x, stripMid - h), ImVec2(p0.x + x, stripMid + h), kDeckCol[d], 2.0f);
            // Bright inner core
            dl->AddLine(ImVec2(p0.x + x, stripMid - h * 0.45f), ImVec2(p0.x + x, stripMid + h * 0.45f), kDeckColHi[d], 2.0f);
        }

        // Beatgrid ticks
        if (deck.bpm() > 0) {
            double period = 60.0 / deck.bpm();
            long n0 = long(std::floor((std::max(0.0, tStart) - deck.firstBeatSec()) / period));
            long n1 = long(std::ceil((std::min(dur, tEnd) - deck.firstBeatSec()) / period));
            for (long n = n0; n <= n1; ++n) {
                double bt = deck.firstBeatSec() + n * period;
                if (bt < tStart || bt > tEnd) continue;
                float bx = timeToX(bt);
                bool down = (n % 4 == 0);
                dl->AddRectFilled(ImVec2(bx - 1, stripTop + stripH - (down ? 7.f : 4.f)),
                                  ImVec2(bx + 1, stripTop + stripH),
                                  down ? IM_COL32(255, 255, 255, 220) : IM_COL32(180, 190, 205, 110));
            }
        }

        // Synced LRC Lyrics Overlay along the Rhythm Wave
        if (showLyrics_ && !ui.lyrics.empty()) {
            for (const auto& ly : ui.lyrics) {
                if (ly.timeSec < tStart - 2.0 || ly.timeSec > tEnd) continue;
                float lx = timeToX(ly.timeSec);
                dl->AddText(ImVec2(lx, stripTop + 1.0f), IM_COL32(235, 245, 255, 230), ly.text.c_str());
            }
        }
    }

    // Center white playhead line + downward triangles (signature VirtualDJ look)
    dl->AddLine(ImVec2(midX, p0.y), ImVec2(midX, p1.y), IM_COL32(245, 248, 255, 230), 1.5f);
    dl->AddTriangleFilled(ImVec2(midX - 5, p0.y), ImVec2(midX + 5, p0.y), ImVec2(midX, p0.y + 7), IM_COL32(245, 248, 255, 255));
    dl->AddTriangleFilled(ImVec2(midX - 4, p0.y + halfH - 3), ImVec2(midX + 4, p0.y + halfH - 3), ImVec2(midX, p0.y + halfH + 3), IM_COL32(220, 225, 235, 220));

    // Drag to scrub top/bottom waveform + Mouse Wheel to Zoom Rhythm Wave!
    ImGui::InvisibleButton("##scrollscrub", ImVec2(width, height));
    if (ImGui::IsItemHovered()) {
        float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f) waveZoomSec_ = std::clamp(waveZoomSec_ - wheel * 1.5f, 4.0f, 24.0f);
    }
    if (ImGui::IsItemActive()) {
        int d = (ImGui::GetIO().MousePos.y < p0.y + halfH) ? 0 : 1;
        auto& deck = engine_.deck(d);
        if (deck.durationSeconds() > 0) {
            float dx = ImGui::GetIO().MouseDelta.x;
            if (dx != 0.0f) deck.seekSeconds(deck.positionSeconds() - (dx / width) * winSec);
        }
    }
    // Zoom +/- mini controls in Pro/Performance layouts (top-right corner of Rhythm Wave)
    if (layoutMode_ >= 2) {
        ImGui::SetCursorScreenPos(ImVec2(p1.x - 110, p0.y + 4));
        ImGui::SetNextItemWidth(100);
        ImGui::SliderFloat("##wzoom", &waveZoomSec_, 4.0f, 24.0f, "Zoom %.0fs");
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::drawDeckOverviewBar(int d, float width, float height) {
    const auto& ui = decks_[d];
    auto& deck = engine_.deck(d);
    const double dur = deck.durationSeconds();
    const double pos = deck.positionSeconds();

    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(14, 15, 18, 255), 2.0f);
    if (dur > 0.0 && !ui.analysis.waveform.empty()) {
        const auto& wf = ui.analysis.waveform;
        const int nBins = int(wf.size());
        float midY = (p0.y + p1.y) * 0.5f;
        float amp = height * 0.44f;
        for (int x = 0; x < int(width); ++x) {
            int bin = std::clamp(int((double(x) / width) * nBins), 0, nBins - 1);
            float pk = std::max(std::fabs(wf[bin].min), std::fabs(wf[bin].max));
            float h = std::max(1.0f, pk * amp);
            double t = (double(x) / width) * dur;
            dl->AddLine(ImVec2(p0.x + x, midY - h), ImVec2(p0.x + x, midY + h),
                        t <= pos ? kDeckColDim[d] : kDeckCol[d], 1.0f);
        }
        // Hot cue ticks
        for (int i = 0; i < 4; ++i) {
            double hs = deck.hotCueSeconds(i);
            if (hs >= 0) {
                float hx = p0.x + float(hs / dur) * width;
                dl->AddLine(ImVec2(hx, p0.y), ImVec2(hx, p1.y), kPadCols[i], 2.0f);
            }
        }
        // Playhead
        float px = p0.x + float(pos / dur) * width;
        dl->AddLine(ImVec2(px, p0.y), ImVec2(px, p1.y), IM_COL32(255, 255, 255, 255), 2.0f);
    }

    char bid[24]; std::snprintf(bid, sizeof(bid), "##ov_%d", d);
    ImGui::InvisibleButton(bid, ImVec2(width, height));
    if (dur > 0.0 && ImGui::IsItemActive()) {
        float frac = std::clamp((ImGui::GetIO().MousePos.x - p0.x) / width, 0.0f, 1.0f);
        deck.seekSeconds(frac * dur);
    }
}

void App::drawDeck(int d, float width, float height) {
    auto& ui = decks_[d];
    auto& deck = engine_.deck(d);
    const bool isRight = (d == 1);

    ImGui::PushID(d);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.185f, 0.195f, 0.21f, 1.0f));
    ImGui::BeginChild("Deck", ImVec2(width, height), true, ImGuiWindowFlags_NoScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos();

    // ---- Deck Header Bar (dark LCD readout strip) ----
    const float hdrH = 54.0f;
    dl->AddRectFilled(ImVec2(wp.x + 6, wp.y + 6), ImVec2(wp.x + width - 6, wp.y + 6 + hdrH), IM_COL32(18, 20, 24, 255), 2.0f);
    // Colored A / B side badge
    float badgeX = isRight ? (wp.x + width - 26) : (wp.x + 6);
    dl->AddRectFilled(ImVec2(badgeX, wp.y + 6), ImVec2(badgeX + 20, wp.y + 6 + hdrH), kDeckCol[d], 2.0f);
    char dChar[2] = { char('A' + d), 0 };
    dl->AddText(ImVec2(badgeX + 6, wp.y + 24), IM_COL32(255, 255, 255, 255), dChar);

    // Track title + BPM / REMAIN
    double pos = deck.positionSeconds(), dur = deck.durationSeconds();
    double effBpm = deck.bpm() * deck.rate();
    std::string titleText = ui.title.empty() ? "Drag a song on this deck to load it" : ui.title;

    float innerLeft = wp.x + (isRight ? 12.0f : 32.0f);
    float innerW = width - 44.0f;
    float statsW = 115.0f;

    if (!isRight) {
        ImGui::SetCursorScreenPos(ImVec2(innerLeft, wp.y + 10));
        ImGui::Text("%s", titleText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerLeft + innerW - statsW, wp.y + 8));
        ImGui::PushStyleColor(ImGuiCol_Text, kDeckVec4[d]);
        if (effBpm > 0) ImGui::Text("%.2f", effBpm); else ImGui::Text("--.--");
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 6);
        if (!ui.analysis.camelot.empty()) ImGui::TextDisabled("%s", ui.analysis.camelot.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerLeft + innerW - statsW, wp.y + 26));
        ImGui::TextDisabled("-%s", formatTime(dur - pos).c_str());
        ImGui::SameLine(0, 4);
        if (ImGui::SmallButton("GRID")) bpmEditDeck_ = d;
        ImGui::SameLine(0, 3);
        if (ImGui::SmallButton("LRC")) lyricsEditDeck_ = d;
        // Overview waveform bar inside header
        ImGui::SetCursorScreenPos(ImVec2(innerLeft, wp.y + 34));
        drawDeckOverviewBar(d, innerW - statsW - 10, 22.0f);
    } else {
        ImGui::SetCursorScreenPos(ImVec2(innerLeft, wp.y + 8));
        ImGui::PushStyleColor(ImGuiCol_Text, kDeckVec4[d]);
        if (effBpm > 0) ImGui::Text("%.2f", effBpm); else ImGui::Text("--.--");
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 6);
        if (!ui.analysis.camelot.empty()) ImGui::TextDisabled("%s", ui.analysis.camelot.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerLeft, wp.y + 26));
        ImGui::TextDisabled("-%s", formatTime(dur - pos).c_str());
        ImGui::SameLine(0, 4);
        if (ImGui::SmallButton("GRID")) bpmEditDeck_ = d;
        ImGui::SameLine(0, 3);
        if (ImGui::SmallButton("LRC")) lyricsEditDeck_ = d;
        ImVec2 ts = ImGui::CalcTextSize(titleText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerLeft + innerW - std::min(ts.x, innerW - statsW - 10), wp.y + 10));
        ImGui::Text("%s", titleText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerLeft + statsW + 10, wp.y + 34));
        drawDeckOverviewBar(d, innerW - statsW - 10, 22.0f);
    }

    // ---- Deck Body: 3 vertical zones (Pads/FX/Loop | Jog+Transport | Pitch Fader) ----
    const float bodyTop = wp.y + hdrH + 14.0f;
    const float bodyH = height - hdrH - 22.0f;
    const float pitchW = 48.0f;
    const float jogR = std::clamp(std::min(bodyH * 0.37f, width * 0.165f), 64.0f, 92.0f);
    const float jogColW = jogR * 2.0f + 22.0f;
    const float padColW = std::max(150.0f, width - pitchW - jogColW - 22.0f);

    float xPad, xJog, xPitch;
    if (!isRight) {
        xPad = wp.x + 10.0f;
        xJog = xPad + padColW + 6.0f;
        xPitch = wp.x + width - pitchW - 8.0f;
    } else {
        xPitch = wp.x + 8.0f;
        xJog = xPitch + pitchW + 6.0f;
        xPad = wp.x + width - padColW - 10.0f;
    }

    // --- Zone 1: PADS + FX KNOBS + LOOP ---
    ImGui::SetCursorScreenPos(ImVec2(xPad, bodyTop));
    ImGui::BeginGroup();
    {
        // PADS header + EDIT button + mode tabs
        ImGui::TextDisabled("PADS");
        ImGui::SameLine(padColW - 36.0f);
        if (ImGui::SmallButton("EDIT")) openPadsEditor_ = true;
        const char* pModes[] = {"HOTCUE", "ROLLS", "LOOPS", "SAMPLER"};
        float tabW = (padColW - 12.0f) / 4.0f;
        for (int m = 0; m < 4; ++m) {
            if (m > 0) ImGui::SameLine(0, 4);
            char mid[16]; std::snprintf(mid, sizeof(mid), "##pm%d", m);
            if (ui::HardwareButton(mid, pModes[m], ImVec2(tabW, 20), ui.padMode == m, kDeckCol[d])) {
                ui.padMode = m;
            }
        }
        ImGui::Dummy(ImVec2(0, 3));
        // 4 Performance Pads with glowing top-left LED squares (exact Freedom DJ Pro mockup!)
        float padW = (padColW - 12.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine(0, 4);
            char pid[16], plbl[24];
            std::snprintf(pid, sizeof(pid), "##pad%d", i);
            bool active = false;
            if (ui.padMode == 0) {
                active = deck.hasHotCue(i);
                std::snprintf(plbl, sizeof(plbl), "Pad %d", i + 1);
            } else if (ui.padMode == 1) {
                const char* rlbl[] = {"1/4", "1/2", "1", "2"};
                std::snprintf(plbl, sizeof(plbl), "Roll %s", rlbl[i]);
            } else if (ui.padMode == 2) {
                const char* llbl[] = {"1 B", "2 B", "4 B", "8 B"};
                std::snprintf(plbl, sizeof(plbl), "%s", llbl[i]);
                active = deck.loopActive() && ui.loopIdx == (i + 1);
            } else {
                int sp = d * 4 + i;
                std::snprintf(plbl, sizeof(plbl), "%s", engine_.sampler().padName(sp).c_str());
                active = engine_.sampler().isPlaying(sp);
            }
            ImU32 ledCol = (d == 0) ? kDeckColHi[0] : kPadCols[i];
            if (ui::LedPad(pid, plbl, ImVec2(padW, 38), active, ledCol)) {
                if (ui.padMode == 0) {
                    if (deck.hasHotCue(i)) deck.triggerHotCue(i);
                    else                   deck.setHotCue(i);
                } else if (ui.padMode == 1) {
                    const double rb[] = {0.25, 0.5, 1.0, 2.0};
                    deck.loopBeats(rb[i]);
                } else if (ui.padMode == 2) {
                    const double lb[] = {1.0, 2.0, 4.0, 8.0};
                    ui.loopIdx = i + 1;
                    deck.loopBeats(lb[i]);
                } else {
                    engine_.sampler().trigger(d * 4 + i);
                }
            }
            if (ui.padMode == 0 && ImGui::IsItemClicked(1)) deck.clearHotCue(i);
        }

        ImGui::Dummy(ImVec2(0, 8));

        // FX Knobs row (exact hardware match: FILTER, FLANGER, CUT — plus ECHO in Pro!)
        ImGui::TextDisabled(layoutMode_ >= 2 ? "FX RACK (FILTER / FLANGER / ECHO / CUT)" : "FX");
        float knobR = (layoutMode_ >= 2) ? 16.5f : 19.0f;
        int nKnobs = (layoutMode_ >= 2) ? 4 : 3;
        float gap = std::max(6.0f, (padColW - knobR * 2.0f * nKnobs) / float(nKnobs));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + gap * 0.35f);
        if (ui::RotaryKnob("##flt", "FILTER", &ui.filter, -1.0f, 1.0f, 0.0f, knobR, kDeckCol[d], true))
            engine_.strip(d).setFilter(ui.filter);
        ImGui::SameLine(0, gap);
        if (ui::RotaryKnob("##flg", "FLANGER", &ui.flanger, 0.0f, 1.0f, 0.0f, knobR, kDeckCol[d], false))
            engine_.fx(d).setFlanger(ui.flanger);
        if (layoutMode_ >= 2) {
            ImGui::SameLine(0, gap);
            if (ui::RotaryKnob("##ech", "ECHO", &ui.echo, 0.0f, 1.0f, 0.0f, knobR, kDeckCol[d], false))
                engine_.fx(d).setEcho(ui.echo);
        }
        ImGui::SameLine(0, gap);
        if (ui::RotaryKnob("##cut", "CUT", &ui.cutFx, 0.0f, 1.0f, 0.0f, knobR, kDeckCol[d], false))
            engine_.fx(d).setCut(ui.cutFx);

        ImGui::Dummy(ImVec2(0, 8));

        // LOOP controls: <  [ 4 ]  >  + SLIP + BRK (Vinyl Brake)
        ImGui::TextDisabled("LOOP / DECK");
        float loopBtnW = (padColW - 18.0f) / 5.0f;
        if (ui::HardwareButton("##lprev", "<", ImVec2(loopBtnW * 0.7f, 26), false, kDeckCol[d])) {
            ui.loopIdx = std::max(0, ui.loopIdx - 1);
            if (deck.loopActive()) deck.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        ImGui::SameLine(0, 3);
        if (ui::HardwareButton("##ltog", kLoopLabels[ui.loopIdx], ImVec2(loopBtnW * 1.1f, 26),
                               deck.loopActive(), IM_COL32(230, 165, 25, 255), IM_COL32(15, 16, 20, 255))) {
            if (deck.loopActive()) deck.setLoopActive(false);
            else                   deck.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        ImGui::SameLine(0, 3);
        if (ui::HardwareButton("##lnext", ">", ImVec2(loopBtnW * 0.7f, 26), false, kDeckCol[d])) {
            ui.loopIdx = std::min(5, ui.loopIdx + 1);
            if (deck.loopActive()) deck.loopBeats(kLoopBeats[ui.loopIdx]);
        }
        ImGui::SameLine(0, 6);
        if (ui::HardwareButton("##slip", "SLIP", ImVec2(loopBtnW * 1.15f, 26), deck.slipMode(), kDeckCol[d])) {
            deck.setSlipMode(!deck.slipMode());
        }
        ImGui::SameLine(0, 3);
        if (ui::HardwareButton("##brk", "BRK", ImVec2(loopBtnW * 1.15f, 26), deck.isBraking(), IM_COL32(215, 42, 58, 255))) {
            deck.brake();
        }
    }
    ImGui::EndGroup();

    // --- Zone 2: JOG WHEEL + CUE / PLAY / SYNC ---
    float jogDrawX = xJog + (jogColW - jogR * 2.0f) * 0.5f;
    ImGui::SetCursorScreenPos(ImVec2(jogDrawX, bodyTop + 2.0f));
    double angle = pos * (33.333 / 60.0) * 6.283185307179586; // 33.3 RPM vinyl rotation
    float scrub = ui::JogWheel("##jog", jogR, angle, deck.isPlaying(), kDeckCol[d], "FREEDOM DJ", effBpm,
                               reinterpret_cast<ImTextureID>(videoSrvs_[d]));
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pay = ImGui::AcceptDragDropPayload("FDJ_TRACK")) {
            startLoadAsync(d, static_cast<const char*>(pay->Data));
        }
        ImGui::EndDragDropTarget();
    }
    if (scrub != 0.0f && dur > 0.0) {
        deck.seekSeconds(std::clamp(pos + scrub, 0.0, dur));
    }

    // Transport buttons under Jog Wheel: CUE | PLAY | SYNC
    float btnY = bodyTop + jogR * 2.0f + 16.0f;
    float tBtnW = (jogColW - 16.0f) / 3.0f;
    ImGui::SetCursorScreenPos(ImVec2(xJog + 4.0f, btnY));
    if (ui::HardwareButton("##cue", "CUE", ImVec2(tBtnW, 32), false, IM_COL32(225, 130, 20, 255))) {
        deck.cue();
    }
    if (ImGui::IsItemClicked(1)) deck.setCue();
    ImGui::SameLine(0, 4);
    bool playing = deck.isPlaying();
    if (ui::HardwareButton("##play", playing ? "PAUSE" : "PLAY", ImVec2(tBtnW, 32), playing, kDeckCol[d])) {
        deck.togglePlay();
    }
    ImGui::SameLine(0, 4);
    if (ui::HardwareButton("##sync", "SYNC", ImVec2(tBtnW, 32), false, kDeckCol[d])) {
        if (engine_.sync(d)) ui.pitchPct = float((deck.rate() - 1.0) * 100.0);
    }

    // --- Zone 3: KEY LOCK ("Match") + VERTICAL PITCH FADER ---
    ImGui::SetCursorScreenPos(ImVec2(xPitch + 4.0f, bodyTop + 2.0f));
    if (ui::HardwareButton("##kl", "KEY", ImVec2(pitchW - 8.0f, 22), ui.keyLock, kDeckCol[d])) {
        ui.keyLock = !ui.keyLock;
        deck.setKeyLock(ui.keyLock);
    }
    ImGui::SetCursorScreenPos(ImVec2(xPitch + 8.0f, bodyTop + 30.0f));
    float pitchFaderH = std::max(120.0f, bodyH - 58.0f);
    if (ui::VerticalFader("##pitch", &ui.pitchPct, -ui.pitchRange, ui.pitchRange, 0.0f,
                          pitchW - 16.0f, pitchFaderH, kDeckCol[d], true)) {
        deck.setRate(1.0 + ui.pitchPct / 100.0);
    }
    ImGui::SetCursorScreenPos(ImVec2(xPitch + 4.0f, bodyTop + 32.0f + pitchFaderH));
    ImGui::TextDisabled("%+.1f%%", ui.pitchPct);

    ImGui::EndChild();
    // Accept drag & drop anywhere on the entire Deck A / Deck B panel!
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pay = ImGui::AcceptDragDropPayload("FDJ_TRACK")) {
            startLoadAsync(d, static_cast<const char*>(pay->Data));
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::PopStyleColor();
    ImGui::PopID();
}

void App::drawCenterMixer(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.165f, 0.175f, 0.19f, 1.0f));
    ImGui::BeginChild("Mixer", ImVec2(width, height), true, ImGuiWindowFlags_NoScrollbar);
    ImVec2 wp = ImGui::GetWindowPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Top 4 Mixer Tabs: AUDIO | VIDEO | SCRATCH | MASTER
    float tabW = (width - 12.0f) * 0.25f;
    const char* mTabs[4] = {"AUDIO", "VIDEO", "SCRATCH", "MASTER"};
    ImGui::SetCursorScreenPos(ImVec2(wp.x + 6, wp.y + 6));
    for (int t = 0; t < 4; ++t) {
        if (t > 0) ImGui::SameLine(0, 0);
        char tid[16]; std::snprintf(tid, sizeof(tid), "##mtab%d", t);
        if (ui::HardwareButton(tid, mTabs[t], ImVec2(tabW, 22), mixerTab_ == t, IM_COL32(68, 74, 84, 255)))
            mixerTab_ = t;
    }

    auto computeVideoXf = [&]() -> float {
        bool pA = engine_.deck(0).isPlaying() && videoSrvs_[0] != nullptr;
        bool pB = engine_.deck(1).isPlaying() && videoSrvs_[1] != nullptr;
        if (pA && !pB && crossfader_ < 0.95f) return 0.0f;
        if (pB && !pA && crossfader_ > 0.05f) return 1.0f;
        return crossfader_;
    };

    const float contentTop = wp.y + 34.0f;
    const float bottomBarY = wp.y + height - 38.0f;

    if (mixerTab_ == 0) {
        // ---- UNIFIED FREEDOM DJ PRO MIXER (matches exact mockup!) ----
        // Top Row: DECK 1 VU | Live Video Preview + Transition | DECK 2 VU
        const float vuSideW = 24.0f;
        const float pvW = width - (vuSideW + 14.0f) * 2.0f;
        const float pvH = std::clamp(pvW * 0.56f, 66.0f, 88.0f);

        // DECK 1 dual segmented VU bar
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 8, contentTop));
        ImGui::TextDisabled("D1");
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 8, contentTop + 16));
        ui::SegmentedVuBar(decks_[0].vuSmooth, 10.0f, pvH - 12.0f, 12);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 20, contentTop + 16));
        ui::SegmentedVuBar(decks_[0].vuSmooth * 0.92f, 10.0f, pvH - 12.0f, 12);

        // Live 16:9 Video Preview in center top (click to toggle Video Out!)
        ImVec2 vp0(wp.x + vuSideW + 14.0f, contentTop + 2.0f);
        ImVec2 vp1(vp0.x + pvW, vp0.y + pvH);
        ui::RenderVideoTransition(dl, vp0, vp1,
                                  reinterpret_cast<ImTextureID>(videoSrvs_[0]),
                                  reinterpret_cast<ImTextureID>(videoSrvs_[1]),
                                  computeVideoXf(), videoTransition_,
                                  masterVuSmooth_, float(ImGui::GetTime()), visualMode_, videoFx_);
        dl->AddRect(vp0, vp1, showVideoOut_ ? IM_COL32(22, 165, 224, 255) : IM_COL32(55, 60, 70, 255), 2.0f);
        ImGui::SetCursorScreenPos(vp0);
        if (ImGui::InvisibleButton("##vidpv0", ImVec2(pvW, pvH))) showVideoOut_ = !showVideoOut_;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to open / close Video Output");

        // DECK 2 dual segmented VU bar
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 30, contentTop));
        ImGui::TextDisabled("D2");
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 30, contentTop + 16));
        ui::SegmentedVuBar(decks_[1].vuSmooth, 10.0f, pvH - 12.0f, 12);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 18, contentTop + 16));
        ui::SegmentedVuBar(decks_[1].vuSmooth * 0.92f, 10.0f, pvH - 12.0f, 12);

        // Transition dropdown + EQ/STEMS switch right beneath video preview
        float row2Y = vp1.y + 6.0f;
        ImGui::SetCursorScreenPos(ImVec2(vp0.x, row2Y));
        ImGui::SetNextItemWidth(pvW - 54.0f);
        ImGui::Combo("##vtrans0", &videoTransition_, kVideoTrans, 10);
        ImGui::SameLine(0, 4);
        if (ui::HardwareButton("##stmsw", stemsMode_ ? "STEM" : "EQ", ImVec2(50, 22), stemsMode_, IM_COL32(55, 110, 175, 255))) {
            stemsMode_ = !stemsMode_;
            engine_.strip(0).setStemsMode(stemsMode_);
            engine_.strip(1).setStemsMode(stemsMode_);
        }

        // Middle Row: Left 3 Knobs | Dual Channel Faders flanking Center Master VU | Right 3 Knobs
        float midTop = row2Y + 28.0f;
        float midAvailH = std::max(105.0f, bottomBarY - midTop - 6.0f);
        float knobR = 13.5f;
        float rowGap = std::min(43.0f, midAvailH / 3.0f);
        float colAX = wp.x + 12.0f;
        float colBX = wp.x + width - knobR * 2.0f - 12.0f;

        auto knobCol = [&](int d, float x) {
            auto& u = decks_[d];
            auto& st = engine_.strip(d);
            ImGui::PushID(200 + d);
            if (stemsMode_) {
                ImGui::SetCursorScreenPos(ImVec2(x, midTop));
                if (ui::RotaryKnob("##voc", "VOC", &u.stemVocal, 0.f, 1.f, 1.f, knobR, kDeckCol[d], false, u.stemVocal < 0.05f))
                    st.setStemVocal(u.stemVocal);
                ImGui::SetCursorScreenPos(ImVec2(x, midTop + rowGap));
                if (ui::RotaryKnob("##ins", "INS", &u.stemInstru, 0.f, 1.f, 1.f, knobR, kDeckCol[d], false, u.stemInstru < 0.05f))
                    st.setStemInstru(u.stemInstru);
                ImGui::SetCursorScreenPos(ImVec2(x, midTop + rowGap * 2.0f));
                if (ui::RotaryKnob("##bt", "BEAT", &u.stemBeat, 0.f, 1.f, 1.f, knobR, kDeckCol[d], false, u.stemBeat < 0.05f))
                    st.setStemBeat(u.stemBeat);
            } else {
                ImGui::SetCursorScreenPos(ImVec2(x, midTop));
                if (ui::RotaryKnob("##hi", "HI", &u.eqHigh, -24.f, 6.f, 0.f, knobR, kDeckCol[d], true, u.killHigh))
                    st.setEqDb(ChannelStrip::High, u.eqHigh);
                ImGui::SetCursorScreenPos(ImVec2(x, midTop + rowGap));
                if (ui::RotaryKnob("##mid", "MID", &u.eqMid, -24.f, 6.f, 0.f, knobR, kDeckCol[d], true, u.killMid))
                    st.setEqDb(ChannelStrip::Mid, u.eqMid);
                ImGui::SetCursorScreenPos(ImVec2(x, midTop + rowGap * 2.0f));
                if (ui::RotaryKnob("##low", "LOW", &u.eqLow, -24.f, 6.f, 0.f, knobR, kDeckCol[d], true, u.killLow))
                    st.setEqDb(ChannelStrip::Low, u.eqLow);
            }
            ImGui::PopID();
        };
        knobCol(0, colAX);
        knobCol(1, colBX);

        // Dual Channel Faders + Dual Master VU Meter right between them!
        float cx = wp.x + width * 0.5f;
        float chFadH = std::min(115.0f, midAvailH - 6.0f);
        float chFadY = midTop + 4.0f;
        ImGui::SetCursorScreenPos(ImVec2(cx - 50.0f, chFadY));
        if (ui::VerticalFader("##fadA", &decks_[0].fader, 0.0f, 1.0f, 1.0f, 26.0f, chFadH, kDeckCol[0], false))
            engine_.strip(0).setFader(decks_[0].fader);

        ImGui::SetCursorScreenPos(ImVec2(cx - 12.0f, chFadY + 4.0f));
        ui::SegmentedVuBar(masterVuSmooth_, 10.0f, chFadH - 8.0f, 14);
        ImGui::SetCursorScreenPos(ImVec2(cx + 2.0f, chFadY + 4.0f));
        ui::SegmentedVuBar(masterVuSmooth_ * 0.96f, 10.0f, chFadH - 8.0f, 14);

        ImGui::SetCursorScreenPos(ImVec2(cx + 24.0f, chFadY));
        if (ui::VerticalFader("##fadB", &decks_[1].fader, 0.0f, 1.0f, 1.0f, 26.0f, chFadH, kDeckCol[1], false))
            engine_.strip(1).setFader(decks_[1].fader);
    } else if (mixerTab_ == 1) {
        // Dedicated VIDEO controls
        float pvW = width - 20.0f;
        float pvH = std::min(125.0f, pvW * 0.56f);
        ImVec2 vp0(wp.x + 10.0f, contentTop + 4.0f);
        ImVec2 vp1(vp0.x + pvW, vp0.y + pvH);
        ui::RenderVideoTransition(dl, vp0, vp1,
                                  reinterpret_cast<ImTextureID>(videoSrvs_[0]),
                                  reinterpret_cast<ImTextureID>(videoSrvs_[1]),
                                  computeVideoXf(), videoTransition_,
                                  masterVuSmooth_, float(ImGui::GetTime()), visualMode_, videoFx_);
        dl->AddRect(vp0, vp1, showVideoOut_ ? IM_COL32(22, 165, 224, 255) : IM_COL32(60, 65, 75, 255), 2.0f);
        ImGui::SetCursorScreenPos(vp0);
        if (ImGui::InvisibleButton("##vidpv", ImVec2(pvW, pvH))) showVideoOut_ = !showVideoOut_;

        ImGui::SetCursorScreenPos(ImVec2(wp.x + 10.0f, vp1.y + 8.0f));
        ImGui::SetNextItemWidth(pvW);
        ImGui::Combo("##vtrans", &videoTransition_, kVideoTrans, 10);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 10.0f, vp1.y + 34.0f));
        ImGui::SetNextItemWidth(pvW);
        ImGui::Combo("##vfx", &videoFx_, kVideoFx, 5);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 10.0f, vp1.y + 60.0f));
        if (ui::HardwareButton("##vout", showVideoOut_ ? "CLOSE VIDEO OUT" : "OPEN VIDEO OUT", ImVec2(pvW * 0.65f, 24),
                               showVideoOut_, IM_COL32(22, 165, 224, 255)))
            showVideoOut_ = !showVideoOut_;
        ImGui::SameLine(0, 4);
        if (ui::HardwareButton("##vedit", "EDIT", ImVec2(pvW * 0.33f, 24), false, IM_COL32(64, 112, 168, 255)))
            openVideoEditor_ = true;
    } else if (mixerTab_ == 2) {
        // SCRATCH MIXER: Dual Vertically Scrolling Waveforms
        ImVec2 sp0(wp.x + 10.0f, contentTop + 4.0f);
        ImVec2 sp1(wp.x + width - 10.0f, bottomBarY - 8.0f);
        dl->AddRectFilled(sp0, sp1, IM_COL32(10, 11, 14, 255), 3.0f);
        float sh = sp1.y - sp0.y, sw = sp1.x - sp0.x;
        float midY = (sp0.y + sp1.y) * 0.5f;
        const double vWin = 6.0;
        for (int d = 0; d < 2; ++d) {
            const auto& wf = decks_[d].analysis.waveform;
            double dur = engine_.deck(d).durationSeconds();
            double pos = engine_.deck(d).positionSeconds();
            float colMidX = sp0.x + sw * (d == 0 ? 0.27f : 0.73f);
            float maxAmp = sw * 0.21f;
            if (dur > 0 && !wf.empty()) {
                for (int y = 0; y < int(sh); y += 2) {
                    double t = pos + (0.5 - double(y) / sh) * vWin;
                    if (t < 0 || t >= dur) continue;
                    int bin = std::clamp(int((t / dur) * wf.size()), 0, int(wf.size()) - 1);
                    float pk = std::max(std::fabs(wf[bin].min), std::fabs(wf[bin].max));
                    float amp = std::max(1.5f, pk * maxAmp);
                    dl->AddLine(ImVec2(colMidX - amp, sp0.y + y), ImVec2(colMidX + amp, sp0.y + y), kDeckCol[d], 2.0f);
                }
            }
        }
        dl->AddLine(ImVec2(sp0.x, midY), ImVec2(sp1.x, midY), IM_COL32(245, 248, 255, 230), 1.5f);
        dl->AddRect(sp0, sp1, IM_COL32(55, 60, 70, 255), 3.0f);
    } else {
        // MASTER PANEL
        ImGui::SetCursorScreenPos(ImVec2(wp.x + 24.0f, contentTop + 14.0f));
        if (ui::RotaryKnob("##mstk", "MASTER", &masterGain_, 0.f, 1.25f, 1.0f, 20.0f, IM_COL32(40, 205, 115, 255)))
            engine_.setMasterGain(masterGain_);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 92.0f, contentTop + 16.0f));
        bool rec = engine_.recorder().isRecording();
        if (ui::HardwareButton("##mrec", rec ? "STOP REC" : "REC WAV", ImVec2(76, 28), rec, IM_COL32(220, 38, 48, 255))) {
            if (rec) engine_.recorder().stop();
            else     engine_.recorder().start(recordPath_, Engine::kSampleRate);
        }
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 92.0f, contentTop + 50.0f));
        ImGui::TextColored(engine_.limiterReduction() < 0.98f ? ImVec4(1.f, 0.45f, 0.2f, 1.f) : ImVec4(0.35f, 0.9f, 0.5f, 1.f), "LIMITER ON");

        ImGui::SetCursorScreenPos(ImVec2(wp.x + 24.0f, contentTop + 100.0f));
        if (ui::RotaryKnob("##hpvol", "HP VOL", &phonesGain_, 0.f, 1.2f, 0.8f, 18.0f, IM_COL32(22, 165, 224, 255)))
            engine_.setHeadphoneGain(phonesGain_);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 66.0f, contentTop + 100.0f));
        if (ui::RotaryKnob("##hpmix", "CUE MIX", &phonesMix_, 0.f, 1.f, 0.5f, 18.0f, IM_COL32(22, 165, 224, 255), true))
            engine_.setHeadphoneMix(phonesMix_);
    }

    // Bottom Row (always visible!): CUE A | Crossfader | CUE B (exact Freedom DJ Pro mockup!)
    ImGui::SetCursorScreenPos(ImVec2(wp.x + 10.0f, bottomBarY));
    if (ui::HardwareButton("##pflA", "CUE", ImVec2(36, 28), decks_[0].pfl, kDeckCol[0])) {
        decks_[0].pfl = !decks_[0].pfl;
        engine_.strip(0).setCue(decks_[0].pfl);
    }
    ImGui::SetCursorScreenPos(ImVec2(wp.x + 52.0f, bottomBarY));
    if (ui::HorizontalCrossfader("##xfader", &crossfader_, width - 104.0f, 28.0f, kDeckCol[0], kDeckCol[1])) {
        engine_.setCrossfader(crossfader_);
    }
    ImGui::SetCursorScreenPos(ImVec2(wp.x + width - 46.0f, bottomBarY));
    if (ui::HardwareButton("##pflB", "CUE", ImVec2(36, 28), decks_[1].pfl, kDeckCol[1])) {
        decks_[1].pfl = !decks_[1].pfl;
        engine_.strip(1).setCue(decks_[1].pfl);
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::drawBrowser(float width, float height) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.085f, 0.095f, 1.0f));

    const float toolW = 30.0f;
    const float col1W = std::clamp(width * 0.15f, 160.0f, 215.0f);
    const float col3W = std::clamp(width * 0.23f, 225.0f, 300.0f);
    const float col4W = std::clamp(width * 0.17f, 175.0f, 240.0f);
    const float col2W = std::max(230.0f, width - toolW - col1W - col3W - col4W - 8.0f);

    // ---- Far-Left Side Toolbar (Back, Pin Shortcut, Pinned Folders) ----
    ImGui::BeginChild("SideToolbar", ImVec2(toolW, height), true, ImGuiWindowFlags_NoScrollbar);
    if (ui::HardwareButton("##fback", "<", ImVec2(22, 22), false, kDeckCol[0]) && !folderHistory_.empty()) {
        auto prev = folderHistory_.back(); folderHistory_.pop_back();
        browserMode_ = 0;
        currentDir_ = prev;
        dirEntries_.clear();
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(prev, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (e.is_directory(ec) || (e.is_regular_file(ec) && isMediaFile(e.path()))) dirEntries_.push_back(e);
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Previous folder");
    ImGui::Dummy(ImVec2(0, 3));
    if (ui::HardwareButton("##fpin", "+", ImVec2(22, 22), false, IM_COL32(40, 195, 105, 255))) {
        if (!currentDir_.empty() && folderShortcuts_.size() < 4) folderShortcuts_.push_back(currentDir_);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pin current folder shortcut");
    for (int i = 0; i < int(folderShortcuts_.size()); ++i) {
        ImGui::Dummy(ImVec2(0, 3));
        char sid[16], slbl[8];
        std::snprintf(sid, sizeof(sid), "##fsc%d", i);
        std::snprintf(slbl, sizeof(slbl), "%d", i + 1);
        if (ui::HardwareButton(sid, slbl, ImVec2(22, 22), browserMode_ == 0 && currentDir_ == folderShortcuts_[i], kDeckCol[0])) {
            browserMode_ = 0; scanFolder(folderShortcuts_[i]);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (right-click: remove)", folderShortcuts_[i].string().c_str());
        if (ImGui::IsItemClicked(1)) { folderShortcuts_.erase(folderShortcuts_.begin() + i); break; }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- Column 1: Folders Tree + Smart Folders + My Lists ----
    ImGui::BeginChild("FoldersPane", ImVec2(col1W, height), true);
    ImGui::TextUnformatted("Local Music");
    ImGui::Separator();
    auto navItem = [&](const char* label, const std::filesystem::path& p, ImVec4 col) {
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        bool sel = (browserMode_ == 0 && currentDir_ == p);
        if (ImGui::Selectable(label, sel)) { browserMode_ = 0; scanFolder(p); }
        ImGui::PopStyleColor();
    };
    navItem("  Music", knownDir(FOLDERID_Music, "C:/"), ImVec4(0.30f, 0.78f, 1.0f, 1.f));
    navItem("  Videos", knownDir(FOLDERID_Videos, "C:/"), ImVec4(0.95f, 0.35f, 0.90f, 1.f));
    navItem("  Desktop", knownDir(FOLDERID_Desktop, "C:/"), ImVec4(0.82f, 0.85f, 0.90f, 1.f));
    navItem("  Downloads", knownDir(FOLDERID_Downloads, "C:/"), ImVec4(0.82f, 0.85f, 0.90f, 1.f));
    if (std::filesystem::exists("d:/freedomdj/tests/data"))
        navItem("  Test WAVs", "d:/freedomdj/tests/data", ImVec4(1.0f, 0.78f, 0.30f, 1.f));

    ImGui::Spacing();
    ImGui::TextDisabled("Smart Folders");
    if (ImGui::Selectable("  History", browserMode_ == 1)) browserMode_ = 1;
    if (ImGui::Selectable("  Top Rated (4-5*)", browserMode_ == 2)) browserMode_ = 2;
    if (ImGui::Selectable("  120-130 BPM", browserMode_ == 3)) browserMode_ = 3;

    ImGui::Spacing();
    ImGui::TextDisabled("My Lists");
    ImGui::SameLine(col1W - 36);
    if (ImGui::SmallButton("+##newpl")) ImGui::OpenPopup("NewListPop");
    if (ImGui::BeginPopup("NewListPop")) {
        ImGui::SetNextItemWidth(140);
        ImGui::InputText("##plname", newPlaylistBuf_, sizeof(newPlaylistBuf_));
        if (ImGui::Button("Create")) { library_.createPlaylist(newPlaylistBuf_); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    for (int i = 0; i < int(library_.playlists().size()); ++i) {
        std::string lbl = "  " + library_.playlists()[i].name + " (" + std::to_string(library_.playlists()[i].tracks.size()) + ")";
        if (ImGui::Selectable(lbl.c_str(), browserMode_ == 4 && activePlaylist_ == i)) {
            browserMode_ = 4; activePlaylist_ = i;
        }
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Drives");
    for (const auto& drv : drives_) {
        std::string lbl = "  " + drv;
        if (ImGui::Selectable(lbl.c_str(), browserMode_ == 0 && currentDir_ == std::filesystem::path(drv))) {
            browserMode_ = 0; scanFolder(drv);
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- Column 2: Track List + Batch Analyze + Context Menu ----
    ImGui::BeginChild("TrackListPane", ImVec2(col2W, height), true);
    if (ImGui::SmallButton("Up") && currentDir_.has_parent_path()) { browserMode_ = 0; scanFolder(currentDir_.parent_path()); }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(col2W * 0.38f);
    ImGui::InputTextWithHint("##search", "Search tracks...", searchBuf_, sizeof(searchBuf_));
    ImGui::SameLine();
    if (batchRunning_.load()) {
        ImGui::TextColored(ImVec4(0.30f, 0.85f, 1.0f, 1.0f), "Analyzing %d/%d...", batchDone_.load(), batchTotal_.load());
    } else if (browserMode_ == 0 && ImGui::SmallButton("Analyze Folder")) {
        std::vector<std::string> todo;
        for (const auto& e : dirEntries_) {
            if (!e.is_directory() && !library_.find(e.path().string())) todo.push_back(e.path().string());
        }
        startBatchAnalyze(todo);
    }

    if (ImGui::BeginTable("TracksTbl", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Title", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Length", ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn("BPM", ImGuiTableColumnFlags_WidthFixed, 46.0f);
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthFixed, 36.0f);
        ImGui::TableSetupColumn("Deck", ImGuiTableColumnFlags_WidthFixed, 54.0f);
        ImGui::TableSetupColumn("+", ImGuiTableColumnFlags_WidthFixed, 22.0f);
        ImGui::TableHeadersRow();

        auto renderRow = [&](int id, const std::filesystem::path& p, bool isDir) -> bool {
            std::string name = p.filename().string();
            if (!isDir && !containsCI(name, searchBuf_)) return false;
            ImGui::TableNextRow();
            ImGui::PushID(id);
            ImGui::TableSetColumnIndex(0);
            if (isDir) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.85f, 0.40f, 1.0f));
                if (ImGui::Selectable(("[DIR] " + name).c_str(), false, ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (ImGui::IsMouseDoubleClicked(0)) {
                        ImGui::PopStyleColor(); ImGui::PopID();
                        scanFolder(p);
                        return true;
                    }
                }
                ImGui::PopStyleColor();
            } else {
                bool sel = (selectedFile_ == p);
                if (ImGui::Selectable(name.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
                    selectedFile_ = p;
                    if (ImGui::IsMouseDoubleClicked(0)) {
                        int target = engine_.deck(0).isPlaying() && !engine_.deck(1).isPlaying() ? 1 : 0;
                        startLoadAsync(target, p.string());
                    }
                }
                // Drag any song/video directly onto Deck A, Deck B, or either Jog Wheel!
                if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                    std::string fullP = p.string();
                    ImGui::SetDragDropPayload("FDJ_TRACK", fullP.c_str(), fullP.size() + 1);
                    ImGui::Text("Drop on Deck A / Deck B: %s", name.c_str());
                    ImGui::EndDragDropSource();
                }
                // Right-click Context Menu (Analyze, Add to List, Track Cleaner, Load)
                if (ImGui::BeginPopupContextItem("RowCtx")) {
                    if (ImGui::MenuItem("Load to Deck A")) startLoadAsync(0, p.string());
                    if (ImGui::MenuItem("Load to Deck B")) startLoadAsync(1, p.string());
                    if (ImGui::MenuItem("Add to Sidelist")) sidelist_.push_back(p);
                    if (ImGui::BeginMenu("Add to List")) {
                        for (int pi = 0; pi < int(library_.playlists().size()); ++pi) {
                            if (ImGui::MenuItem(library_.playlists()[pi].name.c_str()))
                                library_.addToPlaylist(pi, p.string());
                        }
                        ImGui::EndMenu();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Analyze BPM & Key")) startBatchAnalyze({p.string()});
                    if (ImGui::MenuItem("Track Cleaner (Mute/Censor)...")) cleanerPath_ = p.string();
                    ImGui::EndPopup();
                }
            }
            const TrackMeta* m = isDir ? nullptr : library_.find(p.string());
            ImGui::TableSetColumnIndex(1);
            if (m && m->durationSec > 0) ImGui::TextDisabled("%s", formatTime(m->durationSec).c_str());
            else if (isDir) ImGui::TextDisabled("DIR");
            ImGui::TableSetColumnIndex(2);
            if (m && m->bpm > 0) ImGui::Text("%.1f", m->bpm);
            ImGui::TableSetColumnIndex(3);
            if (m && !m->camelot.empty()) ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.f), "%s", m->camelot.c_str());

            ImGui::TableSetColumnIndex(4);
            if (!isDir) {
                ImGui::PushStyleColor(ImGuiCol_Button, kDeckVec4[0]);
                if (ImGui::SmallButton("A")) startLoadAsync(0, p.string());
                ImGui::PopStyleColor();
                ImGui::SameLine(0, 2);
                ImGui::PushStyleColor(ImGuiCol_Button, kDeckVec4[1]);
                if (ImGui::SmallButton("B")) startLoadAsync(1, p.string());
                ImGui::PopStyleColor();
            }
            ImGui::TableSetColumnIndex(5);
            if (!isDir && ImGui::SmallButton("+")) sidelist_.push_back(p);
            ImGui::PopID();
            return false;
        };

        int idx = 0;
        if (browserMode_ == 1) {
            for (const auto& hp : library_.history()) renderRow(idx++, std::filesystem::path(hp), false);
        } else if (browserMode_ == 2) {
            for (const auto& [kp, km] : library_.all()) if (km.rating >= 4) renderRow(idx++, std::filesystem::path(kp), false);
        } else if (browserMode_ == 3) {
            for (const auto& [kp, km] : library_.all()) if (km.bpm >= 120.0 && km.bpm <= 130.0) renderRow(idx++, std::filesystem::path(kp), false);
        } else if (browserMode_ == 4 && activePlaylist_ < int(library_.playlists().size())) {
            for (const auto& tp : library_.playlists()[activePlaylist_].tracks) renderRow(idx++, std::filesystem::path(tp), false);
        } else {
            for (const auto& entry : dirEntries_) {
                if (renderRow(idx++, entry.path(), entry.is_directory())) break;
            }
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- Column 3: SIDEVIEW ----
    ImGui::BeginChild("SideviewPane", ImVec2(col3W, height), true);
    ImGui::TextUnformatted("SIDEVIEW");
    ImGui::Separator();

    ImGui::BeginChild("SideContent", ImVec2(0, height - 56.0f), false);
    if (sideviewTab_ == 0) {
        if (sidelist_.empty()) {
            ImGui::Dummy(ImVec2(0, 30));
            ImGui::TextDisabled("Click '+' on any track to");
            ImGui::TextDisabled("add it to the Sidelist.");
        } else {
            for (int i = 0; i < int(sidelist_.size()); ++i) {
                ImGui::PushID(500 + i);
                if (ImGui::SmallButton("A")) startLoadAsync(0, sidelist_[i].string());
                ImGui::SameLine();
                if (ImGui::SmallButton("B")) startLoadAsync(1, sidelist_[i].string());
                ImGui::SameLine();
                ImGui::TextUnformatted(sidelist_[i].filename().string().c_str());
                ImGui::PopID();
            }
        }
    } else if (sideviewTab_ == 1) {
        // REMIXES / HARMONIC RECOMMENDATIONS (matches BPM within ±8% of active deck!)
        int activeD = engine_.deck(0).isPlaying() ? 0 : (engine_.deck(1).isPlaying() ? 1 : 0);
        double refBpm = engine_.deck(activeD).bpm();
        ImGui::TextDisabled("Compatible with Deck %c (%.1f BPM):", char('A' + activeD), refBpm);
        int shown = 0;
        for (const auto& [p, m] : library_.all()) {
            if (p == decks_[activeD].path) continue;
            if (refBpm > 0 && m.bpm > 0 && std::fabs(m.bpm - refBpm) / refBpm > 0.08) continue;
            ImGui::PushID(600 + shown);
            if (ImGui::SmallButton("A")) startLoadAsync(0, p);
            ImGui::SameLine(0, 2);
            if (ImGui::SmallButton("B")) startLoadAsync(1, p);
            ImGui::SameLine();
            ImGui::Text("%.0f %s %s", m.bpm, m.camelot.c_str(), std::filesystem::path(p).stem().string().c_str());
            ImGui::PopID();
            if (++shown >= 20) break;
        }
        if (shown == 0) ImGui::TextDisabled("Load & analyze more tracks to build recommendations.");
    } else if (sideviewTab_ == 2) {
        // Real 8-pad Audio Sampler
        ImGui::SetNextItemWidth(col3W - 80);
        if (ImGui::SliderFloat("Vol##smp", &samplerGain_, 0.f, 1.2f, "%.0f%%"))
            engine_.sampler().setGain(samplerGain_);
        ImGui::SameLine();
        if (ImGui::SmallButton("STOP")) engine_.sampler().stopAll();
        ImGui::Dummy(ImVec2(0, 3));
        float spW = (col3W - 24.0f) * 0.5f;
        for (int p = 0; p < Sampler::kPads; ++p) {
            if (p % 2 != 0) ImGui::SameLine(0, 4);
            char sid[16]; std::snprintf(sid, sizeof(sid), "##smp%d", p);
            bool on = engine_.sampler().isPlaying(p);
            if (ui::HardwareButton(sid, engine_.sampler().padName(p).c_str(), ImVec2(spW, 24), on, kPadCols[p % 4])) {
                engine_.sampler().trigger(p);
            }
            if (ImGui::IsItemClicked(1)) {
                auto f = openAudioFileDialog(static_cast<HWND>(hwnd_));
                if (!f.empty()) engine_.sampler().loadPad(p, f);
            }
        }
        ImGui::TextDisabled("Right-click pad to load custom audio");
    } else if (sideviewTab_ == 3) {
        // Real Automix Engine
        if (ui::HardwareButton("##amx", automixOn_ ? "AUTOMIX: ON" : "AUTOMIX: OFF",
                               ImVec2(col3W - 18, 28), automixOn_, IM_COL32(30, 185, 95, 255))) {
            automixOn_ = !automixOn_;
        }
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::SetNextItemWidth(col3W - 70);
        ImGui::SliderFloat("Fade##amx", &automixFadeSec_, 2.0f, 16.0f, "%.0f s");
        ImGui::Dummy(ImVec2(0, 4));
        if (ui::HardwareButton("##mixnow", "MIX NOW (Backspace)", ImVec2(col3W - 18, 26), automixFading_, kDeckCol[0])) {
            triggerAutomixNow();
        }
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::TextDisabled("Queue (%d tracks in Sidelist)", int(sidelist_.size()));
        if (automixFading_) ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.5f, 1.f), "Crossfading %.1fs / %.0fs...", automixElapsed_, automixFadeSec_);
    } else if (sideviewTab_ == 4) {
        // KARAOKE SINGER ROTATION MANAGER
        ImGui::SetNextItemWidth(col3W - 76);
        ImGui::InputTextWithHint("##singer", "Singer name...", singerNameBuf_, sizeof(singerNameBuf_));
        ImGui::SameLine();
        if (ImGui::SmallButton("+ ADD") && !selectedFile_.empty()) {
            karaokeQueue_.push_back({singerNameBuf_, selectedFile_});
        }
        if (karaokeQueue_.empty()) {
            ImGui::TextDisabled("Select a song in Browser, type");
            ImGui::TextDisabled("singer name and click + ADD.");
        } else {
            for (int i = 0; i < int(karaokeQueue_.size()); ++i) {
                ImGui::PushID(700 + i);
                if (ImGui::SmallButton("GO")) {
                    int target = engine_.deck(0).isPlaying() && !engine_.deck(1).isPlaying() ? 1 : 0;
                    startLoadAsync(target, karaokeQueue_[i].track.string());
                    videoOverlayText_ = "SINGER: " + karaokeQueue_[i].singer;
                    videoOverlayTimer_ = 10.0f;
                    showVideoOut_ = true;
                    karaokeQueue_.erase(karaokeQueue_.begin() + i);
                    ImGui::PopID();
                    break;
                }
                ImGui::SameLine();
                ImGui::Text("%s - %s", karaokeQueue_[i].singer.c_str(), karaokeQueue_[i].track.stem().string().c_str());
                ImGui::PopID();
            }
        }
    } else {
        // CLONE FOLDER VIEW (browse a second folder inside SideView!)
        if (ImGui::SmallButton("Clone Current Folder")) {
            clonedDir_ = currentDir_;
            clonedEntries_ = dirEntries_;
        }
        if (clonedDir_.empty()) {
            ImGui::TextDisabled("Click above to clone focused folder.");
        } else {
            ImGui::TextDisabled("%s", clonedDir_.filename().string().c_str());
            for (int i = 0; i < int(clonedEntries_.size()); ++i) {
                if (clonedEntries_[i].is_directory()) continue;
                ImGui::PushID(800 + i);
                if (ImGui::SmallButton("A")) startLoadAsync(0, clonedEntries_[i].path().string());
                ImGui::SameLine(0, 2);
                if (ImGui::SmallButton("B")) startLoadAsync(1, clonedEntries_[i].path().string());
                ImGui::SameLine();
                ImGui::TextUnformatted(clonedEntries_[i].path().stem().string().c_str());
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    const char* sTabs[] = {"List", "Mix", "Smp", "Auto", "Kara", "Cln"};
    float stW = (col3W - 24.0f) / 6.0f;
    for (int t = 0; t < 6; ++t) {
        if (t > 0) ImGui::SameLine(0, 2);
        char tid[16]; std::snprintf(tid, sizeof(tid), "##sv%d", t);
        if (ui::HardwareButton(tid, sTabs[t], ImVec2(stW, 20), sideviewTab_ == t, IM_COL32(60, 65, 75, 255)))
            sideviewTab_ = t;
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ---- Column 4: Track Info + Pre-Listen Preview Player ----
    ImGui::BeginChild("InfoPane", ImVec2(col4W, height), true);
    ImGui::TextDisabled("FILE INFO / PREVIEW");
    ImGui::Separator();
    if (!selectedFile_.empty()) {
        // Pre-Listen Preview Player (from browser/fileinfo.html!)
        bool prevOn = engine_.isAnnouncementPlaying();
        if (ui::HardwareButton("##prev", prevOn ? "STOP" : "PLAY", ImVec2(48, 22), prevOn, IM_COL32(30, 185, 95, 255))) {
            if (prevOn) engine_.stopAnnouncement();
            else        engine_.playAnnouncement(selectedFile_.string(), outputMode_ == 1, 0.8f);
        }
        ImGui::SameLine(0, 4);
        float pDur = float(engine_.announcementDurationSeconds());
        float pPos = float(engine_.announcementPositionSeconds());
        ImGui::SetNextItemWidth(col4W - 72);
        if (pDur > 0 && ImGui::SliderFloat("##pseek", &pPos, 0.0f, pDur, "%.0fs")) {
            engine_.seekAnnouncementSeconds(pPos);
        } else if (pDur <= 0) {
            ImGui::TextDisabled("Pre-listen");
        }

        ImGui::TextWrapped("%s", selectedFile_.filename().string().c_str());
        const TrackMeta* m = library_.find(selectedFile_.string());
        if (m) {
            ImGui::TextDisabled("BPM: %.1f  Key: %s (%s)", m->bpm, m->key.c_str(), m->camelot.c_str());
            ImGui::TextDisabled("Plays: %d  Mutes: %d", m->playCount, int(m->muteRegions.size()));
            for (int s = 1; s <= 5; ++s) {
                if (s > 1) ImGui::SameLine(0, 2);
                ImGui::PushStyleColor(ImGuiCol_Text, s <= m->rating ? ImVec4(1.0f, 0.82f, 0.20f, 1.f) : ImVec4(0.35f, 0.38f, 0.44f, 1.f));
                char sid[12]; std::snprintf(sid, sizeof(sid), "*##st%d", s);
                if (ImGui::SmallButton(sid)) { library_.upsert(selectedFile_.string()).rating = s; library_.save(); }
                ImGui::PopStyleColor();
            }
        } else {
            ImGui::TextDisabled("Not analyzed (right-click -> Analyze)");
        }
        ImGui::Dummy(ImVec2(0, 3));
        if (ui::HardwareButton("##infA", "LOAD A", ImVec2((col4W - 22) * 0.5f, 22), true, kDeckCol[0]))
            startLoadAsync(0, selectedFile_.string());
        ImGui::SameLine(0, 4);
        if (ui::HardwareButton("##infB", "LOAD B", ImVec2((col4W - 22) * 0.5f, 22), true, kDeckCol[1]))
            startLoadAsync(1, selectedFile_.string());
    } else {
        ImGui::TextDisabled("Select a track in the");
        ImGui::TextDisabled("browser to inspect or load.");
        ImGui::Spacing();
        ImGui::TextDisabled("Shortcuts:");
        ImGui::TextDisabled("Deck A: Q Play, W Cue, E Sync");
        ImGui::TextDisabled("Deck B: P Play, O Cue, I Sync");
    }
    ImGui::EndChild();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void App::drawLyricsEditorPopup() {
    if (lyricsEditDeck_ >= 0) ImGui::OpenPopup("LYRICS EDITOR (.LRC)");
    if (ImGui::BeginPopupModal("LYRICS EDITOR (.LRC)", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        int d = std::clamp(lyricsEditDeck_, 0, 1);
        auto& ui = decks_[d];
        auto& dk = engine_.deck(d);
        ImGui::Text("Lyrics Editor - Deck %c: %s", char('A' + d), ui.title.c_str());
        ImGui::Separator();
        ImGui::SetNextItemWidth(75); ImGui::InputFloat("Sec", &newLyricTime_, 0, 0, "%.2f");
        ImGui::SameLine();
        if (ImGui::Button("Stamp Now")) newLyricTime_ = float(dk.positionSeconds());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(240); ImGui::InputTextWithHint("##ltxt", "Lyric line...", newLyricText_, sizeof(newLyricText_));
        ImGui::SameLine();
        if (ImGui::Button("+ Add") && newLyricText_[0]) {
            ui.lyrics.push_back({double(newLyricTime_), newLyricText_});
            std::sort(ui.lyrics.begin(), ui.lyrics.end(), [](const auto& a, const auto& b) { return a.timeSec < b.timeSec; });
            newLyricText_[0] = '\0';
        }
        ImGui::Separator();
        ImGui::BeginChild("LrcList", ImVec2(480, 180), true);
        for (int i = 0; i < int(ui.lyrics.size()); ++i) {
            ImGui::PushID(1300 + i);
            ImGui::Text("[%s] %s", formatTime(ui.lyrics[i].timeSec).c_str(), ui.lyrics[i].text.c_str());
            ImGui::SameLine(420);
            if (ImGui::SmallButton("Del")) { ui.lyrics.erase(ui.lyrics.begin() + i); ImGui::PopID(); break; }
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (ImGui::Button("Save .lrc", ImVec2(110, 28)) && !ui.path.empty()) {
            auto lrcPath = std::filesystem::path(ui.path);
            lrcPath.replace_extension(".lrc");
            std::ofstream out(lrcPath, std::ios::trunc);
            for (const auto& ly : ui.lyrics) {
                int mm = int(ly.timeSec) / 60;
                double ss = ly.timeSec - mm * 60.0;
                char buf[32]; std::snprintf(buf, sizeof(buf), "[%02d:%05.2f]", mm, ss);
                out << buf << ly.text << "\n";
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Close", ImVec2(90, 28))) { lyricsEditDeck_ = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void App::drawVideoEditorPopup() {
    if (openVideoEditor_) { ImGui::OpenPopup("VIDEO EDITOR"); openVideoEditor_ = false; }
    if (ImGui::BeginPopupModal("VIDEO EDITOR", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Live Video Overlay, Visuals & Effects Editor");
        ImGui::Separator();
        ImGui::Checkbox("Show Text Banner on Video Out", &vidBannerOn_);
        ImGui::SetNextItemWidth(320);
        ImGui::InputTextWithHint("Banner Text", "e.g. FREEDOM DJ LIVE / EVENT NAME", vidBannerBuf_, sizeof(vidBannerBuf_));
        const char* posLbls[] = {"Top", "Center", "Bottom"};
        ImGui::Combo("Banner Position", &vidBannerPos_, posLbls, 3);
        ImGui::Checkbox("Show Synced Lyrics on Video Out", &showLyrics_);
        ImGui::Combo("Transition", &videoTransition_, kVideoTrans, 10);
        ImGui::Combo("Video FX", &videoFx_, kVideoFx, 5);
        ImGui::Combo("Audio Visualizer", &visualMode_, kVisualModes, 3);
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(100, 28))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void App::drawTrackCleanerPopup() {
    if (!cleanerPath_.empty()) ImGui::OpenPopup("TRACK CLEANER");
    if (ImGui::BeginPopupModal("TRACK CLEANER", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        auto& m = library_.upsert(cleanerPath_);
        ImGui::Text("Non-Destructive Track Cleaner: %s", std::filesystem::path(cleanerPath_).filename().string().c_str());
        ImGui::Separator();
        ImGui::TextDisabled("Add mute/censor regions (silenced live during playback, original file untouched):");
        ImGui::SetNextItemWidth(100); ImGui::InputFloat("Start (s)", &cleanStart_, 0, 0, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100); ImGui::InputFloat("End (s)", &cleanEnd_, 0, 0, "%.2f");
        ImGui::SameLine();
        if (ImGui::Button("+ Add Mute") && cleanEnd_ > cleanStart_) {
            m.muteRegions.push_back({double(cleanStart_), double(cleanEnd_)});
            library_.save();
            for (int d = 0; d < 2; ++d) if (decks_[d].path == cleanerPath_) applyMuteRegionsToDeck(d, cleanerPath_);
        }
        ImGui::Separator();
        for (int i = 0; i < int(m.muteRegions.size()); ++i) {
            ImGui::PushID(1100 + i);
            ImGui::Text("Mute #%d: %.2fs -> %.2fs", i + 1, m.muteRegions[i].startSec, m.muteRegions[i].endSec);
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) {
                m.muteRegions.erase(m.muteRegions.begin() + i);
                library_.save();
                for (int d = 0; d < 2; ++d) if (decks_[d].path == cleanerPath_) applyMuteRegionsToDeck(d, cleanerPath_);
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(100, 28))) { cleanerPath_.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void App::drawPadsEditorPopup() {
    if (openPadsEditor_) { ImGui::OpenPopup("PADS EDITOR"); openPadsEditor_ = false; }
    if (ImGui::BeginPopupModal("PADS EDITOR", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Customize Deck Performance Pads");
        ImGui::Separator();
        const char* acts[] = {"Hot Cue", "Vinyl Brake", "Toggle Slip", "Sync Deck", "Key Lock", "Sampler Trigger"};
        for (int i = 0; i < 4; ++i) {
            ImGui::PushID(1200 + i);
            ImGui::Text("Pad %d:", i + 1);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110); ImGui::InputText("Label", customPadLabel_[i], sizeof(customPadLabel_[i]));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140); ImGui::Combo("Action", &customPadAction_[i], acts, 6);
            ImGui::PopID();
        }
        ImGui::Spacing();
        if (ImGui::Button("Done", ImVec2(100, 28))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void App::drawShoutOutPopup() {
    if (openShoutOut_) { ImGui::OpenPopup("SHOUTOUT"); openShoutOut_ = false; }
    ImGui::SetNextWindowSize(ImVec2(480, 250), ImGuiCond_FirstUseEver);
    if (ImGui::BeginPopupModal("SHOUTOUT", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Voice Announcement Generator (Windows Native TTS)");
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::SetNextItemWidth(440);
        ImGui::InputTextWithHint("##stxt", "Type announcement or DJ drop...", shoutText_, sizeof(shoutText_));
        ImGui::SliderInt("Speech Speed", &shoutRate_, -4, 4);
        ImGui::SliderFloat("Volume", &shoutVol_, 0.1f, 1.5f, "%.0f%%");
        ImGui::Spacing();

        bool busy = shoutGenerating_.load();
        ImGui::BeginDisabled(busy);
        if (ui::HardwareButton("##sgen", "GENERATE", ImVec2(105, 32), false, IM_COL32(64, 112, 168, 255)))
            generateShoutOutAsync(false, false);
        ImGui::SameLine();
        if (ui::HardwareButton("##spfl", "PFL", ImVec2(80, 32), false, IM_COL32(22, 165, 224, 255))) {
            if (shoutReady_) engine_.playAnnouncement("d:/freedomdj/shoutout.wav", true, shoutVol_);
            else             generateShoutOutAsync(true, true);
        }
        ImGui::SameLine();
        if (ui::HardwareButton("##splay", "PLAY MASTER", ImVec2(125, 32), engine_.isAnnouncementPlaying(), IM_COL32(30, 185, 95, 255))) {
            if (shoutReady_) engine_.playAnnouncement("d:/freedomdj/shoutout.wav", false, shoutVol_);
            else             generateShoutOutAsync(true, false);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ui::HardwareButton("##scls", "CLOSE", ImVec2(80, 32), false, IM_COL32(64, 112, 168, 255)))
            ImGui::CloseCurrentPopup();

        if (!shoutStatus_.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("Status: %s", shoutStatus_.c_str());
        }
        ImGui::EndPopup();
    }
}

void App::drawEventSchedulerPopup() {
    if (openScheduler_) { ImGui::OpenPopup("EVENT SCHEDULER"); openScheduler_ = false; }
    ImGui::SetNextWindowSize(ImVec2(580, 380), ImGuiCond_FirstUseEver);
    if (ImGui::BeginPopupModal("EVENT SCHEDULER", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Automate DJ Actions on a Timeline  |  Clock: %.1f s", schedulerClock_);
        ImGui::Separator();

        // Add Event form
        const char* actNames[] = {"Play Sample Pad", "Mix Now (Automix)", "Start Automix", "Play ShoutOut", "Video Text Overlay"};
        ImGui::SetNextItemWidth(130); ImGui::InputText("Name", newEvName_, sizeof(newEvName_));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150); ImGui::Combo("Action", &newEvAction_, actNames, 5);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(75); ImGui::InputFloat("At (s)", &newEvDelay_, 0, 0, "%.0f");
        if (newEvAction_ == 0) {
            ImGui::SetNextItemWidth(120); ImGui::SliderInt("Pad (0-7)", &newEvPad_, 0, 7);
        } else if (newEvAction_ == 3 || newEvAction_ == 4) {
            ImGui::SetNextItemWidth(340); ImGui::InputText("Text", newEvText_, sizeof(newEvText_));
        }
        if (ImGui::Button("+ ADD EVENT", ImVec2(120, 26))) {
            events_.push_back({newEvName_, newEvAction_, newEvPad_, newEvText_, std::max(0.0f, newEvDelay_), false});
        }
        ImGui::SameLine();
        if (ui::HardwareButton("##schgo", schedulerRunning_ ? "STOP SCHEDULER" : "START SCHEDULER",
                               ImVec2(145, 26), schedulerRunning_, IM_COL32(30, 185, 95, 255))) {
            schedulerRunning_ = !schedulerRunning_;
            if (schedulerRunning_) { schedulerClock_ = 0.0f; for (auto& e : events_) e.fired = false; }
        }
        ImGui::SameLine();
        if (ImGui::Button("CLEAR", ImVec2(70, 26))) { events_.clear(); schedulerRunning_ = false; }
        ImGui::SameLine();
        if (ImGui::Button("CLOSE", ImVec2(70, 26))) ImGui::CloseCurrentPopup();

        ImGui::Separator();
        if (ImGui::BeginTable("EvTbl", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(550, 170))) {
            ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 55);
            ImGui::TableSetupColumn("Event", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 130);
            ImGui::TableSetupColumn("Run", ImGuiTableColumnFlags_WidthFixed, 60);
            ImGui::TableHeadersRow();
            for (int i = 0; i < int(events_.size()); ++i) {
                auto& ev = events_[i];
                ImGui::TableNextRow();
                ImGui::PushID(900 + i);
                ImGui::TableSetColumnIndex(0); ImGui::Text("%.0fs%s", ev.triggerInSec, ev.fired ? " *" : "");
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(ev.name.c_str());
                ImGui::TableSetColumnIndex(2); ImGui::TextDisabled("%s", actNames[ev.action]);
                ImGui::TableSetColumnIndex(3);
                if (ImGui::SmallButton("RUN")) runScheduledAction(ev);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndPopup();
    }
}

void App::drawBpmEditorPopup() {
    if (bpmEditDeck_ >= 0) {
        ImGui::OpenPopup("BPM / BEATGRID EDITOR");
    }
    if (ImGui::BeginPopupModal("BPM / BEATGRID EDITOR", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        int d = std::clamp(bpmEditDeck_, 0, 1);
        auto& dk = engine_.deck(d);
        auto& ui = decks_[d];
        double bpm = dk.bpm(), fb = dk.firstBeatSec();

        ImGui::Text("Deck %c: %s", char('A' + d), ui.title.c_str());
        ImGui::Separator();
        ImGui::Text("Current BPM: %.2f   |   First Beat: %.3f s   |   Key: %s (%s)",
                    bpm, fb, ui.analysis.key.c_str(), ui.analysis.camelot.c_str());
        ImGui::Spacing();

        if (ImGui::Button("BPM / 2", ImVec2(80, 28)) && bpm > 40) { bpm *= 0.5; dk.setGrid(bpm, fb); }
        ImGui::SameLine();
        if (ImGui::Button("BPM x 2", ImVec2(80, 28)) && bpm < 260) { bpm *= 2.0; dk.setGrid(bpm, fb); }
        ImGui::SameLine();
        if (ImGui::Button("TAP BPM", ImVec2(90, 28))) {
            double now = ImGui::GetTime();
            double dt = now - lastTapSec_;
            lastTapSec_ = now;
            if (dt > 0.25 && dt < 1.5) {
                bpm = std::round((60.0 / dt) * 100.0) / 100.0;
                dk.setGrid(bpm, fb);
            }
        }
        ImGui::Spacing();
        if (ImGui::Button("Grid -10ms", ImVec2(85, 26))) { fb = std::max(0.0, fb - 0.010); dk.setGrid(bpm, fb); }
        ImGui::SameLine();
        if (ImGui::Button("Grid +10ms", ImVec2(85, 26))) { fb += 0.010; dk.setGrid(bpm, fb); }
        ImGui::SameLine();
        if (ImGui::Button("Set Beat 1 Here", ImVec2(120, 26))) { fb = dk.positionSeconds(); dk.setGrid(bpm, fb); }

        ImGui::Spacing();
        if (ImGui::Button("Save & Close", ImVec2(130, 30))) {
            ui.analysis.bpm = bpm;
            ui.analysis.firstBeatSec = fb;
            if (!ui.path.empty()) {
                auto& m = library_.upsert(ui.path);
                m.bpm = bpm; m.firstBeatSec = fb;
                library_.save();
            }
            bpmEditDeck_ = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void App::drawKeyboardMap(float width) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    struct KeyDef { const char* key; const char* act; int deck; float w; }; // deck: 0=neutral, 1=A(cyan), 2=B(red)
    static const std::vector<std::vector<KeyDef>> rows = {
        {{"`","PFL",0,1.0f},{"1","PLAY",1,1.0f},{"2","CUE",1,1.0f},{"3","STOP",1,1.0f},{"4","LOOP",1,1.0f},{"5","LP/2",1,1.0f},{"6","LPx2",1,1.0f},
         {"7","PLAY",2,1.0f},{"8","CUE",2,1.0f},{"9","STOP",2,1.0f},{"0","LOOP",2,1.0f},{"-","LP/2",2,1.0f},{"=","LPx2",2,1.0f},{"BKSP","MIX NOW",0,1.7f}},
        {{"TAB","",0,1.4f},{"Q","SYNC",1,1.0f},{"W","NDG-",1,1.0f},{"E","NDG+",1,1.0f},{"R","PIT-",1,1.0f},{"T","PIT+",1,1.0f},{"Y","PIT0",1,1.0f},
         {"U","SYNC",2,1.0f},{"I","NDG-",2,1.0f},{"O","NDG+",2,1.0f},{"P","PIT-",2,1.0f},{"[","PIT+",2,1.0f},{"]","PIT0",2,1.0f},{"\\","",0,1.3f}},
        {{"CAPS","",0,1.7f},{"A","PAD1",1,1.0f},{"S","PAD2",1,1.0f},{"D","PAD3",1,1.0f},{"F","PAD4",1,1.0f},{"G","",0,1.0f},{"H","",0,1.0f},
         {"J","PAD1",2,1.0f},{"K","PAD2",2,1.0f},{"L","PAD3",2,1.0f},{";","PAD4",2,1.0f},{"'","",0,1.0f},{"ENTER","",0,2.0f}},
        {{"SHIFT","",0,2.2f},{"Z","",0,1.0f},{"X","",0,1.0f},{"C","",0,1.0f},{"V","",0,1.0f},{"B","",0,1.0f},{"N","",0,1.0f},
         {"M","",0,1.0f},{",","",0,1.0f},{".","",0,1.0f},{"/","",0,1.0f},{"RSHIFT","",0,2.5f}},
        {{"CTRL","",0,1.4f},{"WIN","",0,1.1f},{"ALT","",0,1.1f},{"SPACE","EMERGENCY PLAY",0,5.8f},
         {"<--","XF A",1,1.7f},{"-->","XF B",2,1.7f},{"","",0,1.9f}}
    };
    const float unit = (width - 12.0f) / 14.7f;
    const float keyH = 38.0f;
    float y = p0.y;
    for (const auto& row : rows) {
        float x = p0.x;
        for (const auto& k : row) {
            float kw = k.w * unit - 3.0f;
            ImVec2 k0(x, y), k1(x + kw, y + keyH - 3.0f);
            dl->AddRectFilled(k0, k1, IM_COL32(34, 36, 40, 255), 4.0f);
            dl->AddRect(k0, k1, IM_COL32(62, 66, 74, 255), 4.0f);
            if (k.deck == 1) dl->AddRectFilled(ImVec2(k0.x + 2, k0.y + 1), ImVec2(k1.x - 2, k0.y + 4), kDeckCol[0], 2.0f);
            if (k.deck == 2) dl->AddRectFilled(ImVec2(k0.x + 2, k0.y + 1), ImVec2(k1.x - 2, k0.y + 4), kDeckCol[1], 2.0f);
            if (k.act[0]) dl->AddText(ImVec2(k0.x + 4, k0.y + 6), IM_COL32(230, 236, 245, 255), k.act);
            if (k.key[0]) dl->AddText(ImVec2(k0.x + 4, k1.y - 16), IM_COL32(130, 138, 150, 220), k.key);
            x += k.w * unit;
        }
        y += keyH;
    }
    ImGui::Dummy(ImVec2(width, y - p0.y + 4.0f));
}

void App::drawSettingsPopup() {
    if (openSettings_) {
        ImGui::OpenPopup("FREEDOM DJ SETTINGS");
        openSettings_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(820, 520), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.165f, 0.172f, 0.185f, 1.0f));
    if (ImGui::BeginPopupModal("FREEDOM DJ SETTINGS", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar)) {
        const float sideW = 108.0f;
        const float bodyW = 820.0f - sideW - 24.0f;
        const float bodyH = 472.0f;

        // Left vertical navigation sidebar (matching all 7 VirtualDJ sections)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.125f, 0.138f, 1.0f));
        ImGui::BeginChild("SettingsNav", ImVec2(sideW, bodyH), true);
        const char* navLabels[] = {"AUDIO", "INTERFACE", "CONTROLLERS", "OPTIONS", "EXTENSIONS", "BROADCAST", "RECORD"};
        for (int i = 0; i < 7; ++i) {
            char nid[16]; std::snprintf(nid, sizeof(nid), "##snav%d", i);
            if (ui::HardwareButton(nid, navLabels[i], ImVec2(sideW - 14, 42), settingsTab_ == i,
                                   IM_COL32(62, 68, 78, 255), IM_COL32(255, 255, 255, 255),
                                   IM_COL32(30, 32, 36, 255))) {
                settingsTab_ = i;
            }
            ImGui::Dummy(ImVec2(0, 3));
        }
        ImGui::SetCursorPosY(bodyH - 26);
        ImGui::TextDisabled("  v0.3 GPL-3");
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SameLine(0, 8);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.156f, 0.168f, 1.0f));
        ImGui::BeginChild("SettingsBody", ImVec2(bodyW, bodyH), true);

        const ImU32 kBlueTile = IM_COL32(64, 112, 168, 255);
        const ImU32 kDarkTile = IM_COL32(48, 52, 58, 255);

        if (settingsTab_ == 0) {
            ImGui::TextUnformatted("AUDIO SETTINGS");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 4));

            float colW = (bodyW - 36.0f) / 3.0f;
            ImGui::BeginGroup();
            ImGui::TextDisabled("OUTPUTS");
            if (ui::HardwareButton("##out0", "SPEAKER ONLY", ImVec2(colW, 30), outputMode_ == 0, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                outputMode_ = 0;
            if (ui::HardwareButton("##out1", "SPEAKER + HEADPHONE", ImVec2(colW, 30), outputMode_ == 1, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                outputMode_ = 1;
            if (ui::HardwareButton("##out2", "SEPARATE DECKS", ImVec2(colW, 30), outputMode_ == 2, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                outputMode_ = 2;
            ImGui::EndGroup();

            ImGui::SameLine(0, 8);
            ImGui::BeginGroup();
            ImGui::TextDisabled("HARDWARE");
            if (ui::HardwareButton("##hw0", "COMPUTER AUDIO (WASAPI)", ImVec2(colW, 30), hardwareMode_ == 0, kBlueTile, IM_COL32(255,255,255,255), kDarkTile)) {
                hardwareMode_ = 0;
                if (selectedDevice_ >= int(wasapiOutputs_.size()) && !wasapiOutputs_.empty()) selectedDevice_ = 0;
            }
            if (ui::HardwareButton("##hw1", "USB SOUNDCARD (ASIO)", ImVec2(colW, 30), hardwareMode_ == 1, kBlueTile, IM_COL32(255,255,255,255), kDarkTile)) {
                hardwareMode_ = 1;
                if (!asioDrivers_.empty()) selectedDevice_ = int(wasapiOutputs_.size());
            }
            if (ui::HardwareButton("##hw2", "STEREO TO MONO SPLITTER", ImVec2(colW, 30), hardwareMode_ == 2, kBlueTile, IM_COL32(255,255,255,255), kDarkTile)) {
                hardwareMode_ = 2;
                outputMode_ = 1;
            }
            ImGui::EndGroup();

            ImGui::SameLine(0, 8);
            ImGui::BeginGroup();
            ImGui::TextDisabled("INPUTS (COMING SOON)");
            ui::HardwareButton("##in0", "MICROPHONE", ImVec2(colW, 30), false, kBlueTile, IM_COL32(150,155,165,255), IM_COL32(36,38,42,255));
            ui::HardwareButton("##in1", "TIMECODE (DVS)", ImVec2(colW, 30), false, kBlueTile, IM_COL32(150,155,165,255), IM_COL32(36,38,42,255));
            ui::HardwareButton("##in2", "LINE INPUT", ImVec2(colW, 30), false, kBlueTile, IM_COL32(150,155,165,255), IM_COL32(36,38,42,255));
            ImGui::EndGroup();

            ImGui::Dummy(ImVec2(0, 10));
            ImGui::Separator();
            ImGui::TextDisabled("Outputs Routing");
            ImGui::Dummy(ImVec2(0, 4));

            std::vector<std::string> devLabels;
            for (const auto& w : wasapiOutputs_) devLabels.push_back(w.name + " (WASAPI)");
            for (const auto& a : asioDrivers_)   devLabels.push_back(a + " (ASIO)");
            if (devLabels.empty()) devLabels.push_back("No audio devices found");
            selectedDevice_ = std::clamp(selectedDevice_, 0, int(devLabels.size()) - 1);

            ImGui::Button("master##r1", ImVec2(92, 24));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(bodyW - 295);
            if (ImGui::BeginCombo("##devcombo", devLabels[selectedDevice_].c_str())) {
                for (int i = 0; i < int(devLabels.size()); ++i) {
                    if (ImGui::Selectable(devLabels[i].c_str(), selectedDevice_ == i)) {
                        selectedDevice_ = i;
                        if (hardwareMode_ != 2) hardwareMode_ = (i < int(wasapiOutputs_.size())) ? 0 : 1;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::Button(hardwareMode_ == 2 ? "left (mono)##ch1" : "chan 1 & 2##ch1", ImVec2(92, 24));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(76);
            ImGui::Combo("##bufsel", &bufferSizeIdx_, kBufferLabels, 4);

            if (outputMode_ == 1 || hardwareMode_ == 2) {
                ImGui::Button("headphones##r2", ImVec2(92, 24));
                ImGui::SameLine();
                ImGui::Button((devLabels[selectedDevice_] + "##hdev").c_str(), ImVec2(bodyW - 295, 24));
                ImGui::SameLine();
                ImGui::Button(hardwareMode_ == 2 ? "right (mono)##ch2" : "chan 3 & 4##ch2", ImVec2(92, 24));
            }

            ImGui::Dummy(ImVec2(0, 12));
            ImGui::TextColored(audioOk_ ? ImVec4(0.35f, 0.90f, 0.55f, 1.f) : ImVec4(1.f, 0.35f, 0.35f, 1.f),
                               "Active: %s", audioStatus_.c_str());

            ImGui::SetCursorPos(ImVec2(bodyW * 0.5f - 115.0f, bodyH - 46.0f));
            if (ui::HardwareButton("##apply", "APPLY", ImVec2(120, 34), true, kBlueTile)) startAudioBackend();
            ImGui::SameLine(0, 12);
            if (ui::HardwareButton("##close", "CLOSE", ImVec2(96, 34), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else if (settingsTab_ == 1) {
            ImGui::TextUnformatted("GRAPHICAL INTERFACE");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 6));
            const char* skinNames[4] = {"FreedomDJ - Starter", "FreedomDJ - Essentials", "FreedomDJ - Pro", "FreedomDJ - Performance"};
            const char* skinDesc[4]  = {"2 Decks | 3 FX Knobs | Clean Starter Layout", "2 Decks | Full EQ + Video Mixer", "2 Decks | 4-Knob FX Rack (Filter/Flanger/Echo/Cut)", "2 Decks | Performance Pads + High-Contrast"};
            float cardW = (bodyW - 28.0f) * 0.5f;
            for (int i = 0; i < 4; ++i) {
                if (i % 2 != 0) ImGui::SameLine(0, 8);
                char cid[16]; std::snprintf(cid, sizeof(cid), "##sk%d", i);
                if (ui::HardwareButton(cid, skinNames[i], ImVec2(cardW, 82), layoutMode_ == i, kBlueTile, IM_COL32(255,255,255,255), IM_COL32(36,38,44,255)))
                    layoutMode_ = i;
                if (i == 1) ImGui::Dummy(ImVec2(0, 6));
            }
            ImGui::Dummy(ImVec2(0, 12));
            ImGui::Text("Selected: %s", skinNames[layoutMode_]);
            ImGui::TextDisabled("%s", skinDesc[layoutMode_]);
            ImGui::Dummy(ImVec2(0, 8));
            if (ImGui::Combo("Crossfader Curve", &crossfaderCurve_, kCurveLabels, 3))
                engine_.setCrossfaderCurve(CrossfaderCurve(crossfaderCurve_));
            ImGui::Combo("Default Video Transition", &videoTransition_, kVideoTrans, 10);
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close2", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else if (settingsTab_ == 2) {
            ImGui::TextUnformatted("CONTROLLERS");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 4));
            if (ui::HardwareButton("##ct0", "Keyboard", ImVec2(140, 32), ctrlSubTab_ == 0, kBlueTile, IM_COL32(255,255,255,255), kDarkTile)) ctrlSubTab_ = 0;
            ImGui::SameLine(0, 6);
            if (ui::HardwareButton("##ct1", "MIDI / USB Controllers", ImVec2(170, 32), ctrlSubTab_ == 1, kBlueTile, IM_COL32(255,255,255,255), kDarkTile)) ctrlSubTab_ = 1;
            ImGui::Dummy(ImVec2(0, 10));
            if (ctrlSubTab_ == 0) {
                drawKeyboardMap(bodyW - 16.0f);
                ImGui::TextDisabled("Cyan bar = Deck A  |  Red bar = Deck B  |  All shortcuts active live!");
            } else {
                if (midiControllers_.empty()) {
                    ImGui::TextDisabled("No USB MIDI controllers detected.");
                    ImGui::TextDisabled("Plug in a Pioneer, Numark, Denon or Behringer controller and restart.");
                } else {
                    for (const auto& m : midiControllers_) ImGui::BulletText("%s", m.c_str());
                }
            }
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close3", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else if (settingsTab_ == 3) {
            ImGui::TextUnformatted("OPTIONS & TWEAKS");
            ImGui::Separator();
            ImGui::SetNextItemWidth(bodyW - 100);
            ImGui::InputTextWithHint("Search", "Filter options...", optSearch_, sizeof(optSearch_));
            ImGui::Dummy(ImVec2(0, 6));
            if (ImGui::SliderFloat("Headphone Cue / Master Mix", &phonesMix_, 0.f, 1.f, "%.2f")) engine_.setHeadphoneMix(phonesMix_);
            if (ImGui::SliderFloat("Headphone Volume", &phonesGain_, 0.f, 1.2f, "%.0f%%")) engine_.setHeadphoneGain(phonesGain_);
            if (ImGui::SliderFloat("Automix Fade Duration", &automixFadeSec_, 2.f, 16.f, "%.0f s")) {}
            if (ImGui::SliderFloat("Sampler Volume", &samplerGain_, 0.f, 1.2f, "%.0f%%")) engine_.sampler().setGain(samplerGain_);
            ImGui::Dummy(ImVec2(0, 8));
            ImGui::Separator();
            ImGui::TextDisabled("Categories:");
            const char* cats[12] = {"AUTOMATION", "CONTROLS", "INTERFACE", "AUDIO", "VIDEO", "KARAOKE",
                                    "CONTROLLER", "TIMECODE", "SAMPLER", "BROWSER", "AUTOMIX", "RECORD"};
            for (int i = 0; i < 12; ++i) {
                if (i % 3 != 0) ImGui::SameLine(0, 12);
                ImGui::TextDisabled("  - %s", cats[i]);
            }
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close4", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else if (settingsTab_ == 4) {
            ImGui::TextUnformatted("EXTENSIONS & PLUGINS");
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextUnformatted("Built-in Modules:");
            ImGui::BulletText("Rubber Band R3 Master Tempo & Key Shift (Active)");
            ImGui::BulletText("Windows Media Foundation MP4 Hardware Video Decoder (Active)");
            ImGui::BulletText("Freedom DJ FX Rack: Filter, Flanger, Echo, Reverb, Cut (Active)");
            ImGui::BulletText("8-Pad Audio Sampler + Automix + Live WAV Recorder (Active)");
            ImGui::BulletText("Stems 2.0 AI Separation (ONNX DirectML) - Planned Phase 9");
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close5", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else if (settingsTab_ == 5) {
            ImGui::TextUnformatted("BROADCAST");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 12));
            const char* bModes[4] = {"VIDEO", "AUDIO", "RADIO SERVER", "PODCASTS"};
            float bw = (bodyW - 36.0f) / 4.0f;
            for (int i = 0; i < 4; ++i) {
                if (i > 0) ImGui::SameLine(0, 6);
                char bid[16]; std::snprintf(bid, sizeof(bid), "##bm%d", i);
                if (ui::HardwareButton(bid, bModes[i], ImVec2(bw, 76), bcastMode_ == i, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                    bcastMode_ = i;
            }
            ImGui::Dummy(ImVec2(0, 16));
            ImGui::TextDisabled("Icecast / Shoutcast / RTMP streaming encoder arrives in Phase 13.");
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close6", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextUnformatted("RECORD SESSION");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 12));
            ImGui::SetNextItemWidth(bodyW - 130);
            ImGui::InputText("Filename", recordPath_, sizeof(recordPath_));
            ImGui::TextDisabled("Format: WAV Stereo 48 kHz / 16-bit PCM (uncompressed master output)");
            ImGui::Dummy(ImVec2(0, 18));
            bool rec = engine_.recorder().isRecording();
            ImGui::SetCursorPosX(bodyW * 0.5f - 90.0f);
            if (ui::HardwareButton("##recbtn", rec ? "STOP RECORD" : "START RECORD", ImVec2(180, 42),
                                   rec, IM_COL32(215, 40, 50, 255), IM_COL32(255,255,255,255), kDarkTile)) {
                if (rec) engine_.recorder().stop();
                else     engine_.recorder().start(recordPath_, Engine::kSampleRate);
            }
            ImGui::Dummy(ImVec2(0, 12));
            if (rec) {
                ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.30f, 1.0f),
                                   "RECORDING LIVE: %s -> %s", formatTime(engine_.recorder().recordedSeconds()).c_str(), recordPath_);
            } else if (engine_.recorder().recordedSeconds() > 0.0) {
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.55f, 1.0f),
                                   "Saved %.1f s to %s", engine_.recorder().recordedSeconds(), engine_.recorder().path().c_str());
            }
            ImGui::SetCursorPos(ImVec2(bodyW - 110, bodyH - 44));
            if (ui::HardwareButton("##close7", "CLOSE", ImVec2(96, 32), false, kBlueTile, IM_COL32(255,255,255,255), kDarkTile))
                ImGui::CloseCurrentPopup();
        }

        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
}

} // namespace fdj
