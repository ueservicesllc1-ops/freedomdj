// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include "ui/app.h"

#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace fdj {

namespace {

constexpr unsigned kBufferSizes[] = {64, 128, 256, 512};
const char* kBufferLabels[] = {"64", "128", "256", "512"};
const char* kCurveLabels[] = {"Const Power", "Linear", "Cut"};

const ImU32 kDeckColor[2]     = { IM_COL32(0, 212, 255, 255),  IM_COL32(255, 64, 129, 255) };
const ImU32 kDeckColorDim[2]  = { IM_COL32(0, 140, 180, 140),  IM_COL32(190, 40, 95, 140)  };
const ImVec4 kDeckVec4[2]     = { ImVec4(0.0f, 0.83f, 1.0f, 1.0f), ImVec4(1.0f, 0.25f, 0.51f, 1.0f) };

const ImU32 kHotCueCols[8] = {
    IM_COL32(255, 82, 82, 255),   IM_COL32(255, 171, 64, 255),
    IM_COL32(255, 238, 88, 255),  IM_COL32(105, 240, 174, 255),
    IM_COL32(64, 196, 255, 255),  IM_COL32(124, 77, 255, 255),
    IM_COL32(234, 128, 252, 255), IM_COL32(255, 110, 180, 255)
};

bool isAudioFile(const std::filesystem::path& p) {
    auto ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".wav" || ext == ".mp3" || ext == ".flac";
}

std::string formatTime(double sec) {
    if (sec < 0) sec = 0;
    int m = int(sec) / 60;
    int s = int(sec) % 60;
    int ms = int((sec - std::floor(sec)) * 10.0);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d.%d", m, s, ms);
    return buf;
}

std::string openAudioFileDialog(HWND owner) {
    char file[MAX_PATH] = {};
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = "Audio Files (*.mp3;*.wav;*.flac)\0*.mp3;*.wav;*.flac\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) return std::string(file);
    return {};
}

std::filesystem::path defaultMusicDir() {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &path)) && path) {
        std::filesystem::path p(path);
        CoTaskMemFree(path);
        if (std::filesystem::exists(p)) return p;
    }
    return std::filesystem::path("d:/freedomdj/tests/data");
}

bool containsCaseInsensitive(const std::string& hay, const char* needle) {
    if (!needle || !needle[0]) return true;
    std::string h = hay, n = needle;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

} // namespace

App::App() = default;
App::~App() { shutdown(); }

bool App::init(void* hwnd) {
    hwnd_ = hwnd;
    applyTheme();

    asioDrivers_ = AsioDevice::listDrivers();
    // Default to WASAPI so it works immediately even if an ASIO device is unplugged;
    // user can switch to ASIO in one click from the top bar.
    selectedBackend_ = 0;
    bufferSizeIdx_ = 2; // 256 frames
    startAudioBackend();

    currentDir_ = defaultMusicDir();
    // If Music folder is empty, fall back to tests/data so user has immediate test tracks.
    scanFolder(currentDir_);
    if (dirEntries_.empty() && std::filesystem::exists("d:/freedomdj/tests/data")) {
        currentDir_ = "d:/freedomdj/tests/data";
        scanFolder(currentDir_);
    }

    // Preload test tracks if available so the user immediately sees waveforms!
    if (std::filesystem::exists("d:/freedomdj/tests/data/test120.wav"))
        startLoadAsync(0, "d:/freedomdj/tests/data/test120.wav");
    if (std::filesystem::exists("d:/freedomdj/tests/data/test128.wav"))
        startLoadAsync(1, "d:/freedomdj/tests/data/test128.wav");

    return true;
}

void App::shutdown() {
    engine_.stop();
}

void App::applyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 6.0f;
    s.FrameRounding = 4.0f;
    s.GrabRounding = 4.0f;
    s.ScrollbarRounding = 4.0f;
    s.WindowPadding = ImVec2(8, 8);
    s.FramePadding = ImVec2(6, 4);
    s.ItemSpacing = ImVec2(6, 5);
    s.GrabMinSize = 14.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.07f, 0.08f, 0.10f, 1.00f);
    c[ImGuiCol_ChildBg]         = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
    c[ImGuiCol_PopupBg]         = ImVec4(0.11f, 0.12f, 0.16f, 0.96f);
    c[ImGuiCol_Border]          = ImVec4(0.20f, 0.23f, 0.29f, 1.00f);
    c[ImGuiCol_FrameBg]         = ImVec4(0.15f, 0.17f, 0.22f, 1.00f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(0.20f, 0.23f, 0.30f, 1.00f);
    c[ImGuiCol_FrameBgActive]   = ImVec4(0.24f, 0.28f, 0.36f, 1.00f);
    c[ImGuiCol_Button]          = ImVec4(0.18f, 0.20f, 0.26f, 1.00f);
    c[ImGuiCol_ButtonHovered]   = ImVec4(0.25f, 0.29f, 0.38f, 1.00f);
    c[ImGuiCol_ButtonActive]    = ImVec4(0.30f, 0.36f, 0.46f, 1.00f);
    c[ImGuiCol_SliderGrab]      = ImVec4(0.00f, 0.75f, 0.95f, 1.00f);
    c[ImGuiCol_SliderGrabActive]= ImVec4(0.20f, 0.88f, 1.00f, 1.00f);
    c[ImGuiCol_Header]          = ImVec4(0.18f, 0.22f, 0.30f, 1.00f);
    c[ImGuiCol_HeaderHovered]   = ImVec4(0.24f, 0.30f, 0.40f, 1.00f);
    c[ImGuiCol_HeaderActive]    = ImVec4(0.28f, 0.36f, 0.48f, 1.00f);
    c[ImGuiCol_Text]            = ImVec4(0.92f, 0.94f, 0.97f, 1.00f);
    c[ImGuiCol_TextDisabled]    = ImVec4(0.50f, 0.54f, 0.62f, 1.00f);
}

void App::startAudioBackend() {
    engine_.stop();
    unsigned buf = kBufferSizes[bufferSizeIdx_];
    if (selectedBackend_ == 0) {
        audioOk_ = engine_.start(buf);
        if (audioOk_) {
            char msg[128];
            std::snprintf(msg, sizeof(msg), "WASAPI 48 kHz | %u frames (%.1f ms)", buf, 1000.0 * buf / 48000.0);
            audioStatus_ = msg;
        } else {
            audioStatus_ = "WASAPI failed to start";
        }
    } else {
        const std::string& drv = asioDrivers_[selectedBackend_ - 1];
        audioOk_ = engine_.startAsio(drv, buf);
        if (audioOk_) {
            const auto& info = engine_.asioInfo();
            char msg[192];
            std::snprintf(msg, sizeof(msg), "ASIO: %s | %u Hz | %u fr (out %.1f ms) | %u ch",
                          info.driver.c_str(), info.sampleRate, info.bufferFrames,
                          info.outputLatencyMs, info.outputChannels);
            audioStatus_ = msg;
        } else {
            audioStatus_ = "ASIO error: " + engine_.asioInfo().error;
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
        if (!res.track) {
            res.error = "Failed to decode: " + path;
        } else {
            res.analysis = analyzeTrack(*res.track, 1024);
        }
        std::lock_guard<std::mutex> lk(loadMtx_);
        completedLoads_.push_back(std::move(res));
    }).detach();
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
            ui.title = "Load error";
            statusBanner_ = r.error;
            continue;
        }
        ui.path = r.path;
        ui.title = std::filesystem::path(r.path).filename().string();
        ui.analysis = std::move(r.analysis);
        ui.pitchPct = 0.0f;
        engine_.deck(r.deck).load(std::move(r.track));
        engine_.deck(r.deck).setRate(1.0);
        engine_.deck(r.deck).setKeyLock(ui.keyLock);
        engine_.deck(r.deck).setKeyShift(ui.keyShift);
        if (ui.analysis.bpm > 0)
            engine_.deck(r.deck).setGrid(ui.analysis.bpm, ui.analysis.firstBeatSec);
        statusBanner_ = "Loaded " + ui.title;
    }
}

void App::onDropFile(const std::string& path, bool rightHalf) {
    if (isAudioFile(path)) startLoadAsync(rightHalf ? 1 : 0, path);
}

void App::scanFolder(const std::filesystem::path& dir) {
    dirEntries_.clear();
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return;
    currentDir_ = dir;
    std::snprintf(pathBuf_, sizeof(pathBuf_), "%s", currentDir_.string().c_str());

    std::vector<std::filesystem::directory_entry> dirs, files;
    for (auto& e : std::filesystem::directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (e.is_directory(ec)) dirs.push_back(e);
        else if (e.is_regular_file(ec) && isAudioFile(e.path())) files.push_back(e);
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
    if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) engine_.deck(0).togglePlay();
    if (ImGui::IsKeyPressed(ImGuiKey_W, false)) engine_.deck(0).cue();
    if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
        if (engine_.sync(0)) decks_[0].pitchPct = float((engine_.deck(0).rate() - 1.0) * 100.0);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) engine_.deck(1).togglePlay();
    if (ImGui::IsKeyPressed(ImGuiKey_O, false)) engine_.deck(1).cue();
    if (ImGui::IsKeyPressed(ImGuiKey_I, false)) {
        if (engine_.sync(1)) decks_[1].pitchPct = float((engine_.deck(1).rate() - 1.0) * 100.0);
    }
}

void App::render(float width, float height) {
    pollPendingLoads();
    handleShortcuts();

    // Update smoothed VU meters
    for (int d = 0; d < 2; ++d) {
        float pk = engine_.strip(d).peak();
        decks_[d].vuSmooth = pk > decks_[d].vuSmooth ? pk : decks_[d].vuSmooth * 0.88f;
    }
    float mp = engine_.masterPeak();
    masterVuSmooth_ = mp > masterVuSmooth_ ? mp : masterVuSmooth_ * 0.88f;

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("FreedomDJRoot", nullptr, flags);

    const float pad = 8.0f;
    const float usableW = width - pad * 2;
    const float topH = 40.0f;
    const float waveH = 110.0f;
    const float browserH = std::max(160.0f, height * 0.26f);
    const float middleH = std::max(280.0f, height - topH - waveH - browserH - 36.0f);

    drawTopBar(usableW);
    drawDualWaveforms(usableW, waveH);

    // Middle row: Deck A | Mixer | Deck B
    const float mixerW = std::clamp(usableW * 0.26f, 260.0f, 340.0f);
    const float deckW = (usableW - mixerW - 12.0f) * 0.5f;

    drawDeckPanel(0, deckW, middleH);
    ImGui::SameLine();
    drawMixerPanel(mixerW, middleH);
    ImGui::SameLine();
    drawDeckPanel(1, deckW, middleH);

    drawBrowserPanel(usableW, browserH);

    ImGui::End();
}

void App::drawTopBar(float width) {
    ImGui::BeginChild("TopBar", ImVec2(width, 38), true, ImGuiWindowFlags_NoScrollbar);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.85f, 1.0f, 1.0f));
    ImGui::TextUnformatted("FREEDOM DJ");
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 14);
    ImGui::TextDisabled("v0.1 | GPL-3.0");
    ImGui::SameLine(0, 20);

    // Audio backend selector
    ImGui::TextUnformatted("Audio:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200);
    std::string curLabel = selectedBackend_ == 0 ? "WASAPI (Default)" : ("ASIO: " + asioDrivers_[selectedBackend_ - 1]);
    if (ImGui::BeginCombo("##Backend", curLabel.c_str())) {
        if (ImGui::Selectable("WASAPI (Default)", selectedBackend_ == 0)) {
            selectedBackend_ = 0;
            startAudioBackend();
        }
        for (int i = 0; i < int(asioDrivers_.size()); ++i) {
            std::string lbl = "ASIO: " + asioDrivers_[i];
            if (ImGui::Selectable(lbl.c_str(), selectedBackend_ == i + 1)) {
                selectedBackend_ = i + 1;
                startAudioBackend();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72);
    if (ImGui::Combo("##Buf", &bufferSizeIdx_, kBufferLabels, 4)) {
        startAudioBackend();
    }
    ImGui::SameLine(0, 12);
    ImGui::PushStyleColor(ImGuiCol_Text, audioOk_ ? ImVec4(0.35f, 0.95f, 0.55f, 1.f) : ImVec4(1.f, 0.35f, 0.35f, 1.f));
    ImGui::TextUnformatted(audioStatus_.c_str());
    ImGui::PopStyleColor();

    if (!statusBanner_.empty()) {
        ImGui::SameLine(0, 18);
        ImGui::TextDisabled("| %s", statusBanner_.c_str());
    }
    ImGui::EndChild();
}

void App::drawDualWaveforms(float width, float height) {
    ImGui::BeginChild("DualWave", ImVec2(width, height), true, ImGuiWindowFlags_NoScrollbar);
    float stripH = (height - 20.0f) * 0.5f;
    float stripW = width - 16.0f;
    drawWaveformStrip(0, stripW, stripH, true);
    drawWaveformStrip(1, stripW, stripH, true);
    ImGui::EndChild();
}

void App::drawWaveformStrip(int d, float width, float height, bool zoomed) {
    const auto& ui = decks_[d];
    auto& deck = engine_.deck(d);
    const double dur = deck.durationSeconds();
    const double pos = deck.positionSeconds();

    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(14, 16, 22, 255), 4.0f);
    dl->AddRect(p0, p1, IM_COL32(45, 52, 68, 255), 4.0f);

    const float midY = (p0.y + p1.y) * 0.5f;
    const float halfH = height * 0.44f;
    dl->AddLine(ImVec2(p0.x, midY), ImVec2(p1.x, midY), IM_COL32(40, 45, 58, 255));

    if (dur > 0.0 && !ui.analysis.waveform.empty()) {
        const auto& wf = ui.analysis.waveform;
        const int nBins = int(wf.size());
        const double winSec = zoomed ? 12.0 : dur; // 12-second scrolling window when zoomed
        const double tStart = zoomed ? (pos - winSec * 0.35) : 0.0;
        const double tEnd   = zoomed ? (tStart + winSec) : dur;

        auto timeToX = [&](double t) {
            return p0.x + float((t - tStart) / (tEnd - tStart)) * width;
        };

        // Active loop highlight
        if (deck.loopActive()) {
            float lx0 = std::clamp(timeToX(deck.loopInSeconds()), p0.x, p1.x);
            float lx1 = std::clamp(timeToX(deck.loopOutSeconds()), p0.x, p1.x);
            if (lx1 > lx0) dl->AddRectFilled(ImVec2(lx0, p0.y + 1), ImVec2(lx1, p1.y - 1), IM_COL32(255, 215, 0, 48));
        }

        // Waveform bars
        const int cols = std::max(1, int(width));
        const int step = zoomed ? 2 : 1;
        for (int x = 0; x < cols; x += step) {
            double t = tStart + (double(x) / cols) * (tEnd - tStart);
            if (t < 0 || t >= dur) continue;
            int bin = std::clamp(int((t / dur) * nBins), 0, nBins - 1);
            float mn = wf[bin].min, mx = wf[bin].max;
            float y0 = midY - mx * halfH;
            float y1 = midY - mn * halfH;
            if (y1 - y0 < 1.5f) { y0 = midY - 0.75f; y1 = midY + 0.75f; }
            ImU32 col = (t <= pos && !zoomed) ? kDeckColorDim[d] : kDeckColor[d];
            dl->AddLine(ImVec2(p0.x + x, y0), ImVec2(p0.x + x, y1), col, float(step));
        }

        // Beatgrid lines
        if (deck.bpm() > 0) {
            double beatPeriod = 60.0 / deck.bpm();
            long firstN = long(std::floor((std::max(0.0, tStart) - deck.firstBeatSec()) / beatPeriod));
            long lastN  = long(std::ceil((std::min(dur, tEnd) - deck.firstBeatSec()) / beatPeriod));
            int skip = (!zoomed && (lastN - firstN) > 80) ? 4 : 1;
            for (long n = firstN; n <= lastN; ++n) {
                if (skip > 1 && (n % skip) != 0) continue;
                double bt = deck.firstBeatSec() + n * beatPeriod;
                if (bt < tStart || bt > tEnd) continue;
                float bx = timeToX(bt);
                bool downbeat = (n % 4 == 0);
                ImU32 bc = downbeat ? IM_COL32(255, 255, 255, 130) : IM_COL32(255, 255, 255, 45);
                dl->AddLine(ImVec2(bx, p0.y + 1), ImVec2(bx, p1.y - 1), bc, downbeat ? 1.5f : 1.0f);
            }
        }

        // Main cue marker
        double cueS = deck.cueSeconds();
        if (cueS >= tStart && cueS <= tEnd) {
            float cx = timeToX(cueS);
            dl->AddLine(ImVec2(cx, p0.y), ImVec2(cx, p1.y), IM_COL32(255, 165, 0, 220), 2.0f);
        }

        // Hot cue markers
        for (int i = 0; i < Deck::kHotCues; ++i) {
            double hs = deck.hotCueSeconds(i);
            if (hs >= tStart && hs <= tEnd) {
                float hx = timeToX(hs);
                dl->AddLine(ImVec2(hx, p0.y), ImVec2(hx, p1.y), kHotCueCols[i], 2.0f);
            }
        }

        // Playhead
        float px = timeToX(pos);
        if (px >= p0.x && px <= p1.x)
            dl->AddLine(ImVec2(px, p0.y), ImVec2(px, p1.y), IM_COL32(255, 255, 255, 255), 2.0f);
    }

    // Label
    char tag[64];
    std::snprintf(tag, sizeof(tag), "%c  %s", char('A' + d), zoomed ? "BEATGRID" : "OVERVIEW");
    dl->AddText(ImVec2(p0.x + 6, p0.y + 3), IM_COL32(220, 230, 245, 190), tag);

    // Invisible button for click/drag seeking on the overview (or scrubbing on zoomed)
    char btnId[32];
    std::snprintf(btnId, sizeof(btnId), "##wf_%d_%d", d, zoomed ? 1 : 0);
    ImGui::InvisibleButton(btnId, ImVec2(width, height));
    if (dur > 0.0 && ImGui::IsItemActive()) {
        float mx = ImGui::GetIO().MousePos.x;
        float frac = std::clamp((mx - p0.x) / width, 0.0f, 1.0f);
        if (!zoomed) {
            deck.seekSeconds(frac * dur);
        } else if (ImGui::IsMouseClicked(0)) {
            double winSec = 12.0;
            double tStart = pos - winSec * 0.35;
            deck.seekSeconds(std::clamp(tStart + frac * winSec, 0.0, dur));
        }
    }
}

void App::drawVuMeter(float level, float width, float height) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, IM_COL32(18, 20, 26, 255), 3.0f);

    float db = level > 1e-5f ? 20.0f * std::log10(level) : -60.0f;
    float norm = std::clamp((db + 48.0f) / 48.0f, 0.0f, 1.0f);

    constexpr int segs = 16;
    int lit = int(std::round(norm * segs));
    float segH = (height - 4.0f) / segs;
    for (int i = 0; i < segs; ++i) {
        float y1 = p1.y - 2.0f - i * segH;
        float y0 = y1 - segH + 1.5f;
        ImU32 col = IM_COL32(35, 38, 46, 255);
        if (i < lit) {
            if (i >= 14)      col = IM_COL32(255, 55, 55, 255);
            else if (i >= 11) col = IM_COL32(255, 200, 40, 255);
            else              col = IM_COL32(40, 225, 110, 255);
        }
        dl->AddRectFilled(ImVec2(p0.x + 2, y0), ImVec2(p1.x - 2, y1), col, 1.0f);
    }
    ImGui::Dummy(ImVec2(width, height));
}

void App::drawDeckPanel(int d, float width, float height) {
    auto& ui = decks_[d];
    auto& deck = engine_.deck(d);

    ImGui::PushID(d);
    ImGui::BeginChild("DeckPanel", ImVec2(width, height), true);

    // Header: Deck badge + Title + Load button
    ImGui::PushStyleColor(ImGuiCol_Text, kDeckVec4[d]);
    ImGui::Text("DECK %c", char('A' + d));
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::SmallButton("LOAD...")) {
        auto p = openAudioFileDialog(static_cast<HWND>(hwnd_));
        if (!p.empty()) startLoadAsync(d, p);
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(ui.title.c_str());

    // Stats row: Time + Remaining + BPM
    double pos = deck.positionSeconds(), dur = deck.durationSeconds();
    double effBpm = deck.bpm() * deck.rate();
    ImGui::Text("%s / %s  (-%s)", formatTime(pos).c_str(), formatTime(dur).c_str(), formatTime(dur - pos).c_str());
    ImGui::SameLine(width - 155);
    ImGui::PushStyleColor(ImGuiCol_Text, kDeckVec4[d]);
    if (effBpm > 0) ImGui::Text("BPM %6.2f (%+.1f%%)", effBpm, ui.pitchPct);
    else            ImGui::TextUnformatted("BPM  ---");
    ImGui::PopStyleColor();

    // Overview waveform (click anywhere to seek!)
    drawWaveformStrip(d, width - 16.0f, 46.0f, false);

    // Transport buttons
    bool playing = deck.isPlaying();
    ImGui::PushStyleColor(ImGuiCol_Button, playing ? ImVec4(0.10f, 0.65f, 0.30f, 1.f) : ImVec4(0.20f, 0.23f, 0.30f, 1.f));
    if (ImGui::Button(playing ? "PAUSE" : "PLAY", ImVec2(78, 34))) deck.togglePlay();
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.42f, 0.05f, 1.f));
    if (ImGui::Button("CUE", ImVec2(64, 34))) deck.cue();
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::Button("SET CUE", ImVec2(68, 34))) deck.setCue();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, kDeckVec4[d]);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.07f, 0.10f, 1.f));
    if (ImGui::Button("SYNC", ImVec2(64, 34))) {
        if (engine_.sync(d)) {
            ui.pitchPct = float((deck.rate() - 1.0) * 100.0);
        } else {
            statusBanner_ = "Both decks need analyzed tracks to Sync";
        }
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ui.keyLock ? ImVec4(0.15f, 0.50f, 0.85f, 1.f) : ImVec4(0.18f, 0.20f, 0.26f, 1.f));
    if (ImGui::Button("KEY LOCK", ImVec2(78, 34))) {
        ui.keyLock = !ui.keyLock;
        deck.setKeyLock(ui.keyLock);
    }
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Pitch / Tempo slider + range + reset
    ImGui::SetNextItemWidth(width - 175.0f);
    if (ImGui::SliderFloat("Pitch", &ui.pitchPct, -ui.pitchRange, ui.pitchRange, "%+.2f%%")) {
        deck.setRate(1.0 + ui.pitchPct / 100.0);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("0%")) { ui.pitchPct = 0.0f; deck.setRate(1.0); }
    ImGui::SameLine();
    char rngLbl[16];
    std::snprintf(rngLbl, sizeof(rngLbl), "+/-%.0f%%", ui.pitchRange);
    if (ImGui::SmallButton(rngLbl)) {
        ui.pitchRange = (ui.pitchRange < 10.f) ? 16.f : (ui.pitchRange < 20.f ? 50.f : 8.f);
    }

    // Key Shift (active with Key Lock)
    ImGui::BeginDisabled(!ui.keyLock);
    ImGui::SetNextItemWidth(width - 175.0f);
    if (ImGui::SliderFloat("Key", &ui.keyShift, -12.0f, 12.0f, "%+.1f st")) {
        deck.setKeyShift(ui.keyShift);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset##key")) { ui.keyShift = 0.0f; deck.setKeyShift(0.0); }
    ImGui::EndDisabled();

    ImGui::Separator();

    // Auto-Loops
    ImGui::TextUnformatted("LOOP:");
    ImGui::SameLine();
    const double beats[] = {0.5, 1, 2, 4, 8, 16};
    const char* bLbl[] = {"1/2", "1", "2", "4", "8", "16"};
    for (int i = 0; i < 6; ++i) {
        if (ImGui::Button(bLbl[i], ImVec2(36, 24))) deck.loopBeats(beats[i]);
        ImGui::SameLine();
    }
    bool lpOn = deck.loopActive();
    ImGui::PushStyleColor(ImGuiCol_Button, lpOn ? ImVec4(0.85f, 0.65f, 0.05f, 1.f) : ImVec4(0.18f, 0.20f, 0.26f, 1.f));
    if (ImGui::Button(lpOn ? "EXIT" : "OFF", ImVec2(48, 24))) deck.setLoopActive(false);
    ImGui::PopStyleColor();

    // Hot Cues (2 rows x 4 pads)
    ImGui::TextDisabled("HOT CUES (click: set/jump, right-click: clear)");
    float padW = (width - 16.0f - 18.0f) / 4.0f;
    for (int i = 0; i < Deck::kHotCues; ++i) {
        if (i % 4 != 0) ImGui::SameLine();
        bool has = deck.hasHotCue(i);
        ImVec4 col = has ? ImGui::ColorConvertU32ToFloat4(kHotCueCols[i]) : ImVec4(0.16f, 0.18f, 0.24f, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Button, col);
        if (has) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.08f, 1.f));
        char lbl[32];
        if (has) std::snprintf(lbl, sizeof(lbl), "C%d %s##hc%d", i + 1, formatTime(deck.hotCueSeconds(i)).c_str(), i);
        else     std::snprintf(lbl, sizeof(lbl), "CUE %d##hc%d", i + 1, i);
        if (ImGui::Button(lbl, ImVec2(padW, 28))) {
            if (has) deck.triggerHotCue(i);
            else     deck.setHotCue(i);
        }
        if (ImGui::IsItemClicked(1)) deck.clearHotCue(i);
        if (has) ImGui::PopStyleColor();
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();
    ImGui::PopID();
}

void App::drawMixerPanel(float width, float height) {
    ImGui::BeginChild("MixerPanel", ImVec2(width, height), true);
    ImGui::TextDisabled("MIXER");
    ImGui::SameLine(width - 96);
    float gr = engine_.limiterReduction();
    if (gr < 0.99f) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.4f, 0.2f, 1.f));
        ImGui::Text("LIM %.1fdB", 20.0f * std::log10(gr));
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled("LIM OK");
    }

    float colW = (width - 28.0f) * 0.5f;
    auto drawStrip = [&](int d) {
        auto& ui = decks_[d];
        auto& st = engine_.strip(d);
        ImGui::PushID(100 + d);
        ImGui::BeginGroup();
        ImGui::PushStyleColor(ImGuiCol_Text, kDeckVec4[d]);
        ImGui::Text("CH %c", char('A' + d));
        ImGui::PopStyleColor();

        ImGui::SetNextItemWidth(colW - 6);
        if (ImGui::SliderFloat("##trim", &ui.trimDb, -12.f, 12.f, "Trim %+.1f")) st.setTrimDb(ui.trimDb);

        auto eqRow = [&](const char* name, float& val, bool& kill, ChannelStrip::Band band) {
            ImGui::SetNextItemWidth(colW - 36);
            char id[16]; std::snprintf(id, sizeof(id), "##%s", name);
            if (ImGui::SliderFloat(id, &val, -24.f, 6.f, "%s %+.0f")) st.setEqDb(band, val);
            if (ImGui::IsItemClicked(1)) { val = 0.f; st.setEqDb(band, 0.f); }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, kill ? ImVec4(0.85f, 0.18f, 0.22f, 1.f) : ImVec4(0.18f, 0.20f, 0.26f, 1.f));
            char kid[16]; std::snprintf(kid, sizeof(kid), "K##k%s", name);
            if (ImGui::Button(kid, ImVec2(24, 0))) { kill = !kill; st.setEqKill(band, kill); }
            ImGui::PopStyleColor();
        };
        eqRow("HI",  ui.eqHigh, ui.killHigh, ChannelStrip::High);
        eqRow("MID", ui.eqMid,  ui.killMid,  ChannelStrip::Mid);
        eqRow("LOW", ui.eqLow,  ui.killLow,  ChannelStrip::Low);

        ImGui::SetNextItemWidth(colW - 6);
        if (ImGui::SliderFloat("##flt", &ui.filter, -1.f, 1.f, "FLT %+.2f")) st.setFilter(ui.filter);
        if (ImGui::IsItemClicked(1)) { ui.filter = 0.f; st.setFilter(0.f); }

        ImGui::PushStyleColor(ImGuiCol_Button, ui.pfl ? ImVec4(0.0f, 0.65f, 0.85f, 1.f) : ImVec4(0.18f, 0.20f, 0.26f, 1.f));
        if (ImGui::Button("PFL", ImVec2(colW - 6, 22))) { ui.pfl = !ui.pfl; st.setCue(ui.pfl); }
        ImGui::PopStyleColor();

        // Channel Fader + VU side by side
        float faderH = 84.0f;
        if (ImGui::VSliderFloat("##fader", ImVec2(28, faderH), &ui.fader, 0.f, 1.f, "")) st.setFader(ui.fader);
        ImGui::SameLine();
        drawVuMeter(ui.vuSmooth, 14, faderH);
        if (d == 0) {
            ImGui::SameLine(0, 10);
            drawVuMeter(masterVuSmooth_, 14, faderH);
        }

        ImGui::EndGroup();
        ImGui::PopID();
    };

    drawStrip(0);
    ImGui::SameLine(0, 10);
    drawStrip(1);

    ImGui::Separator();

    // Master & Headphones
    ImGui::SetNextItemWidth(width - 80);
    if (ImGui::SliderFloat("Master", &masterGain_, 0.f, 1.25f, "%.0f%%")) engine_.setMasterGain(masterGain_);
    ImGui::SetNextItemWidth(width - 80);
    if (ImGui::SliderFloat("CueMix", &phonesMix_, 0.f, 1.f, "%.2f")) engine_.setHeadphoneMix(phonesMix_);

    // Crossfader
    ImGui::SetNextItemWidth(width - 16);
    if (ImGui::SliderFloat("##xf", &crossfader_, 0.f, 1.f, "A  <---  XFADER (%.2f)  --->  B")) {
        engine_.setCrossfader(crossfader_);
    }
    if (ImGui::IsItemClicked(1)) { crossfader_ = 0.5f; engine_.setCrossfader(0.5f); }
    ImGui::SetNextItemWidth(width - 16);
    if (ImGui::Combo("##xfcurve", &crossfaderCurve_, kCurveLabels, 3)) {
        engine_.setCrossfaderCurve(CrossfaderCurve(crossfaderCurve_));
    }

    ImGui::EndChild();
}

void App::drawBrowserPanel(float width, float height) {
    ImGui::BeginChild("BrowserPanel", ImVec2(width, height), true);

    if (ImGui::Button("Up")) {
        if (currentDir_.has_parent_path()) scanFolder(currentDir_.parent_path());
    }
    ImGui::SameLine();
    if (ImGui::Button("Music")) scanFolder(defaultMusicDir());
    ImGui::SameLine();
    if (ImGui::Button("Test WAVs") && std::filesystem::exists("d:/freedomdj/tests/data"))
        scanFolder("d:/freedomdj/tests/data");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(width * 0.42f);
    if (ImGui::InputText("##path", pathBuf_, sizeof(pathBuf_), ImGuiInputTextFlags_EnterReturnsTrue)) {
        scanFolder(std::filesystem::path(pathBuf_));
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(width * 0.25f);
    ImGui::InputTextWithHint("##search", "Filter tracks...", searchBuf_, sizeof(searchBuf_));

    ImGui::Separator();

    ImGui::BeginChild("BrowserList", ImVec2(0, 0), false);
    if (ImGui::BeginTable("Files", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn("Load", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableHeadersRow();

        int idx = 0;
        for (const auto& entry : dirEntries_) {
            std::string name = entry.path().filename().string();
            bool isDir = entry.is_directory();
            if (!isDir && !containsCaseInsensitive(name, searchBuf_)) continue;

            ImGui::TableNextRow();
            ImGui::PushID(idx++);

            ImGui::TableSetColumnIndex(0);
            if (isDir) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.85f, 0.40f, 1.0f));
                if (ImGui::Selectable(("[DIR] " + name).c_str(), false, ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (ImGui::IsMouseDoubleClicked(0)) {
                        auto target = entry.path();
                        ImGui::PopStyleColor();
                        ImGui::PopID();
                        scanFolder(target);
                        break;
                    }
                }
                ImGui::PopStyleColor();
            } else {
                if (ImGui::Selectable(name.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (ImGui::IsMouseDoubleClicked(0)) {
                        // Load to whichever deck is not currently playing, default A.
                        int targetDeck = engine_.deck(0).isPlaying() && !engine_.deck(1).isPlaying() ? 1 : 0;
                        startLoadAsync(targetDeck, entry.path().string());
                    }
                }
            }

            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", isDir ? "Folder" : entry.path().extension().string().c_str());

            ImGui::TableSetColumnIndex(2);
            if (!isDir) {
                if (ImGui::SmallButton("Deck A")) startLoadAsync(0, entry.path().string());
                ImGui::SameLine();
                if (ImGui::SmallButton("Deck B")) startLoadAsync(1, entry.path().string());
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    ImGui::EndChild();
}

} // namespace fdj
