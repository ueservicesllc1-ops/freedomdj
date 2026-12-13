// Freedom DJ - GPL-3.0-or-later
#pragma once
#include <array>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "analysis/analyzer.h"
#include "engine/engine.h"
#include "library/library.h"
#include "video/video_player.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;

namespace fdj {

struct LyricLine {
    double timeSec = 0.0;
    std::string text;
};

struct KaraokeEntry {
    std::string singer;
    std::filesystem::path track;
};

struct ScheduledEvent {
    std::string name;
    int action = 0;       // 0=Play Sample, 1=Mix Now, 2=Start Automix, 3=Play ShoutOut, 4=Video Overlay Text
    int paramInt = 0;     // sample pad index
    std::string paramStr; // shoutout / overlay text
    float triggerInSec = 10.0f;
    bool fired = false;
};

struct DeckUiState {
    std::string title;
    std::string path;
    Analysis analysis;
    std::vector<LyricLine> lyrics;
    bool loading = false;

    // Mixer strip
    float trimDb = 0.0f;
    float eqLow = 0.0f, eqMid = 0.0f, eqHigh = 0.0f;
    bool killLow = false, killMid = false, killHigh = false;
    float stemVocal = 1.0f, stemInstru = 1.0f, stemBeat = 1.0f;
    float filter = 0.0f;
    float fader = 1.0f;
    bool pfl = false;

    // Deck controls & FX
    float flanger = 0.0f;
    float echo = 0.0f;
    float reverb = 0.0f;
    float cutFx = 0.0f;
    float pitchPct = 0.0f;     // -16..+16
    float pitchRange = 16.0f;
    float keyShift = 0.0f;     // -12..+12 semitones
    bool keyLock = false;
    int padMode = 0;           // 0=HOT CUES, 1=ROLLS, 2=LOOPS, 3=SAMPLER
    int loopIdx = 3;           // index into {0.5, 1, 2, 4, 8, 16}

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

    bool init(void* hwnd, ID3D11Device* d3dDev, ID3D11DeviceContext* d3dCtx);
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
    void drawScrollingWaveforms(float width, float height);
    void drawDeck(int d, float width, float height);
    void drawDeckOverviewBar(int d, float width, float height);
    void drawCenterMixer(float width, float height);
    void drawBrowser(float width, float height);
    void drawSettingsPopup();
    void drawBpmEditorPopup();
    void drawShoutOutPopup();
    void drawEventSchedulerPopup();
    void drawTrackCleanerPopup();
    void drawPadsEditorPopup();
    void drawLyricsEditorPopup();
    void drawVideoEditorPopup();
    void drawKeyboardMap(float width);
    void startBatchAnalyze(const std::vector<std::string>& paths);
    void pollBatchAnalyze();
    void applyMuteRegionsToDeck(int d, const std::string& path);
    void updateAutomix(float dt);
    void updateScheduler(float dt);
    void runScheduledAction(const ScheduledEvent& ev);
    void triggerAutomixNow();
    void generateShoutOutAsync(bool playAfter, bool pflOnly);
    void handleShortcuts();

    Engine engine_;
    void* hwnd_ = nullptr;
    ID3D11Device* d3dDev_ = nullptr;
    ID3D11DeviceContext* d3dCtx_ = nullptr;
    std::array<DeckUiState, 2> decks_;
    std::array<VideoPlayer, 2> videos_;
    std::array<ID3D11ShaderResourceView*, 2> videoSrvs_{nullptr, nullptr};
    int videoTransition_ = 0; // default clean Fade (no overlap when paused!)
    int visualMode_ = 0;      // 0=Spectrum, 1=Neon Tunnel, 2=Pulse Rings
    int videoFx_ = 0;         // 0=None, 1=Strobe, 2=Zoom Pulse, 3=Cinema Bars, 4=Neon Tint
    bool showVideoOut_ = false;

    // Mixer global UI state
    int mixerTab_ = 0; // 0 = AUDIO, 1 = VIDEO
    bool stemsMode_ = true; // default Stems (VOCAL/INSTRU/BEAT) like VirtualDJ Starter!
    int bpmEditDeck_ = -1;
    double lastTapSec_ = 0.0;
    Library library_;
    // Browser view mode: 0=Folder, 1=History, 2=Smart:TopRated, 3=Smart:120-130BPM, 4=Playlist(activePlaylist_)
    int browserMode_ = 0;
    int activePlaylist_ = 0;
    char newPlaylistBuf_[64] = "Party Mix";

    // Batch background analyzer
    std::atomic<bool> batchRunning_{false};
    std::atomic<int> batchDone_{0}, batchTotal_{0};
    std::mutex batchMtx_;
    std::vector<TrackMeta> batchResults_;

    // Track Cleaner, Pads Editor, Lyrics Editor & Video Editor popups
    std::string cleanerPath_;
    float cleanStart_ = 10.0f, cleanEnd_ = 12.0f;
    bool openPadsEditor_ = false;
    int lyricsEditDeck_ = -1;
    char newLyricText_[160] = "";
    float newLyricTime_ = 0.0f;
    bool openVideoEditor_ = false;
    char vidBannerBuf_[128] = "";
    int vidBannerPos_ = 2; // 0=Top, 1=Center, 2=Bottom
    bool vidBannerOn_ = false;
    std::array<int, 4> customPadAction_{{0, 1, 2, 3}}; // 0=HotCue1..4, 1=Brake, 2=Slip, 3=Sync, 4=KeyLock, 5=Sampler0..3
    char customPadLabel_[4][24] = {"CUE 1", "BRAKE", "SLIP", "AIRHORN"};
    float crossfader_ = 0.5f;
    int crossfaderCurve_ = 0;
    float masterGain_ = 0.85f;
    float phonesGain_ = 0.8f;
    float phonesMix_ = 0.5f;
    float masterVuSmooth_ = 0.0f;
    int layoutMode_ = 0; // 0=STARTER, 1=PRO

    // Audio settings & Settings dialog
    std::vector<DeviceInfo> wasapiOutputs_;
    std::vector<std::string> asioDrivers_;
    std::vector<std::string> midiControllers_;
    int settingsTab_ = 0;      // 0=AUDIO, 1=INTERFACE, 2=CONTROLLERS, 3=OPTIONS, 4=EXTENSIONS, 5=BROADCAST, 6=RECORD
    int ctrlSubTab_ = 0;       // 0=Keyboard, 1=MIDI Controllers
    int bcastMode_ = 1;        // 0=Video, 1=Audio, 2=Radio Server, 3=Podcasts
    int outputMode_ = 0;
    int hardwareMode_ = 0;
    int selectedDevice_ = 0;
    int bufferSizeIdx_ = 2;
    std::string audioStatus_ = "Audio stopped";
    bool audioOk_ = false;
    bool openSettings_ = false;

    // Recorder + Broadcast + Options UI state
    char recordPath_[260] = "d:/freedomdj/recordings/session_01.wav";
    char optSearch_[64] = {};
    float samplerGain_ = 0.75f;

    // Automix state
    bool automixOn_ = false;
    bool automixFading_ = false;
    int automixFromDeck_ = 0;
    float automixFadeSec_ = 6.0f;
    float automixElapsed_ = 0.0f;

    // Top Section: Rhythm Wave, ShoutOut, Event Scheduler, Video Text Overlay
    float waveZoomSec_ = 10.0f;   // 4..24 seconds visible
    bool showLyrics_ = true;
    bool openShoutOut_ = false;
    bool openScheduler_ = false;
    char shoutText_[256] = "Welcome to Freedom DJ live in the mix!";
    int shoutRate_ = 0;           // -4..+4
    float shoutVol_ = 0.9f;
    std::atomic<bool> shoutGenerating_{false};
    bool shoutReady_ = false;
    std::string shoutStatus_;

    bool schedulerRunning_ = false;
    float schedulerClock_ = 0.0f;
    std::vector<ScheduledEvent> events_;
    char newEvName_[64] = "DJ Drop";
    int newEvAction_ = 0;
    int newEvPad_ = 0;
    float newEvDelay_ = 15.0f;
    char newEvText_[128] = "FREEDOM DJ LIVE";
    std::string videoOverlayText_;
    float videoOverlayTimer_ = 0.0f;

    // Background loader
    std::mutex loadMtx_;
    std::vector<PendingLoad> completedLoads_;
    std::string statusBanner_;

    // File browser + Side Toolbar + 6-tab SideView + Info
    std::filesystem::path currentDir_;
    std::vector<std::filesystem::path> folderHistory_;
    std::vector<std::filesystem::path> folderShortcuts_;
    std::filesystem::path clonedDir_;
    std::vector<std::filesystem::directory_entry> clonedEntries_;
    std::vector<std::filesystem::directory_entry> dirEntries_;
    std::vector<std::string> drives_;
    std::vector<std::filesystem::path> sidelist_;
    std::vector<KaraokeEntry> karaokeQueue_;
    char singerNameBuf_[64] = "Guest Singer";
    std::filesystem::path selectedFile_;
    int sideviewTab_ = 0; // 0=Sidelist, 1=Remixes, 2=Sampler, 3=Automix, 4=Karaoke, 5=Clone
    char searchBuf_[128] = {};
};

} // namespace fdj
