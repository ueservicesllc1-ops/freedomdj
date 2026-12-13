// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "analysis/analyzer.h"
#include "engine/engine.h"

namespace fdj {

struct DeckUiState {
    std::string title = "No track loaded";
    std::string path;
    Analysis analysis;
    bool loading = false;

    // UI mirrors for mixer controls (written to Engine on change)
    float trimDb = 0.0f;
    float eqLow = 0.0f, eqMid = 0.0f, eqHigh = 0.0f;
    bool killLow = false, killMid = false, killHigh = false;
    float filter = 0.0f;
    float fader = 1.0f;
    bool pfl = false;

    // Deck controls
    float pitchPct = 0.0f;     // -16..+16 (or ±50)
    float pitchRange = 16.0f;  // 8, 16, or 50
    float keyShift = 0.0f;     // -12..+12 semitones
    bool keyLock = false;

    // Smooth VU meter display
    float vuSmooth = 0.0f;
};

struct PendingLoad {
    int deck = -1;
    std::string path;
    std::unique_ptr<Track> track;
    Analysis analysis;
    std::string error;
};

class App {
public:
    App();
    ~App();

    bool init(void* hwnd);
    void shutdown();
    void render(float width, float height);
    void onDropFile(const std::string& path, bool rightHalf);

private:
    void applyTheme();
    void pollPendingLoads();
    void startLoadAsync(int deckIdx, const std::string& path);
    void scanFolder(const std::filesystem::path& dir);
    void startAudioBackend();

    void drawTopBar(float width);
    void drawDualWaveforms(float width, float height);
    void drawDeckPanel(int d, float width, float height);
    void drawMixerPanel(float width, float height);
    void drawBrowserPanel(float width, float height);
    void drawWaveformStrip(int d, float width, float height, bool zoomed);
    void drawVuMeter(float level, float width, float height);
    void handleShortcuts();

    Engine engine_;
    void* hwnd_ = nullptr;
    std::array<DeckUiState, 2> decks_;

    // Mixer global UI state
    float crossfader_ = 0.5f;
    int crossfaderCurve_ = 0; // 0=ConstPower, 1=Linear, 2=Cut
    float masterGain_ = 0.8f;
    float phonesGain_ = 0.8f;
    float phonesMix_ = 0.5f;
    float masterVuSmooth_ = 0.0f;

    // Audio settings
    std::vector<std::string> asioDrivers_;
    int selectedBackend_ = 0; // 0 = WASAPI, 1..N = ASIO driver index + 1
    int bufferSizeIdx_ = 1;   // 0=64, 1=128, 2=256, 3=512
    std::string audioStatus_ = "Audio stopped";
    bool audioOk_ = false;

    // Background loader
    std::mutex loadMtx_;
    std::vector<PendingLoad> completedLoads_;
    std::string statusBanner_;

    // File browser
    std::filesystem::path currentDir_;
    std::vector<std::filesystem::directory_entry> dirEntries_;
    char searchBuf_[128] = {};
    char pathBuf_[512] = {};
};

} // namespace fdj
