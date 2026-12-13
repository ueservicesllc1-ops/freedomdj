// Freedom DJ - GPL-3.0-or-later
// Phase 1 console DJ: two decks + crossfader. Commands read from stdin.
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#include "engine/engine.h"
#include "analysis/analyzer.h"

static int deckIndex(const std::string& s) { return (s == "a" || s == "A" || s == "1") ? 0 : 1; }

int main(int argc, char** argv) {
    fdj::Engine eng;
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--list-asio") {
        auto d = fdj::AsioDevice::listDrivers();
        std::cout << "ASIO drivers (" << d.size() << "):\n";
        for (auto& n : d) std::cout << "  " << n << "\n";
        return 0;
    }
    if (mode == "--asio" && argc > 2) {
        unsigned buf = argc > 3 ? unsigned(std::atoi(argv[3])) : 0;
        if (!eng.startAsio(argv[2], buf)) { std::cerr << "ASIO start failed: " << eng.asioInfo().error << "\n"; return 1; }
        auto& i = eng.asioInfo();
        std::cout << "ASIO " << i.driver << ": " << i.sampleRate << " Hz, buffer " << i.bufferFrames << " frames ("
                  << 1000.0 * i.bufferFrames / i.sampleRate << " ms), outputs " << i.outputChannels
                  << ", reported output latency " << i.outputLatencyMs << " ms\n";
    } else if (!eng.start(256)) { std::cerr << "Audio start failed\n"; return 1; }
    std::cout << "Freedom DJ CLI. Commands: load <a|b> <file>, play|pause|cue|setcue <a|b>,\n"
                 "  seek <a|b> <sec>, pitch <a|b> <rate>, gain <a|b> <0-1>, xf <0-1>, master <0-1>,\n"
                 "  analyze <a|b>, keylock <a|b> on|off, keyshift <a|b> <semitones>,\n  loop <a|b> <beats|0>, hotset|hot <a|b> <0-7>, sync <a|b>, status, wait <sec>, quit\n";
    std::string line;
    while (std::cout << "> " && std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd, d;
        in >> cmd;
        if (cmd == "quit") break;
        if (cmd == "wait") { double s = 0; in >> s; std::this_thread::sleep_for(std::chrono::duration<double>(s)); continue; }
        if (cmd == "xf")     { float v; in >> v; eng.setCrossfader(v); continue; }
        if (cmd == "master") { float v; in >> v; eng.setMasterGain(v); continue; }
        if (cmd == "status") {
            for (int i = 0; i < 2; ++i) {
                auto& k = eng.deck(i);
                std::cout << "Deck " << char('A' + i) << (k.isPlaying() ? " PLAY " : " STOP ")
                          << std::fixed << std::setprecision(2) << k.positionSeconds() << "/" << k.durationSeconds()
                          << "s rate " << k.rate() << " peak " << k.peakLevel() << "\n";
            }
            std::cout << "Master peak " << eng.masterPeak() << "\n";
            continue;
        }
        in >> d;
        if (d.empty()) { std::cout << "?\n"; continue; }
        auto& deck = eng.deck(deckIndex(d));
        if (cmd == "load") {
            std::string path; std::getline(in >> std::ws, path);
            auto t = fdj::loadTrack(path, fdj::Engine::kSampleRate);
            if (!t) std::cout << "Cannot load: " << path << "\n";
            else { std::cout << "Loaded " << std::fixed << std::setprecision(1) << t->seconds() << " s\n"; deck.load(std::move(t)); }
        }
        else if (cmd == "analyze") {
            if (!deck.track()) { std::cout << "No track\n"; continue; }
            auto an = fdj::analyzeTrack(*deck.track());
            std::cout << std::fixed << std::setprecision(2) << "BPM " << an.bpm << "  first beat " << an.firstBeatSec
                      << " s  confidence " << an.confidence << "\n";
            deck.setGrid(an.bpm, an.firstBeatSec);
        }
        else if (cmd == "keylock") { std::string v; in >> v; deck.setKeyLock(v != "off"); }
        else if (cmd == "keyshift") { double v; in >> v; deck.setKeyShift(v); }
        else if (cmd == "loop")   { double b; in >> b; if (b > 0) deck.loopBeats(b); else deck.setLoopActive(false); }
        else if (cmd == "hotset") { int i; in >> i; deck.setHotCue(i); }
        else if (cmd == "hot")    { int i; in >> i; deck.triggerHotCue(i); }
        else if (cmd == "sync")   { if (!eng.sync(deckIndex(d))) std::cout << "Need analyzed tracks on both decks\n"; }
        else if (cmd == "play")   deck.play();
        else if (cmd == "pause")  deck.pause();
        else if (cmd == "cue")    deck.cue();
        else if (cmd == "setcue") deck.setCue();
        else if (cmd == "seek")   { double v; in >> v; deck.seekSeconds(v); }
        else if (cmd == "pitch")  { double v; in >> v; deck.setRate(v); }
        else if (cmd == "gain")   { float v; in >> v; deck.setGain(v); }
        else if (cmd == "eq")     { std::string b; float v; in >> b >> v; eng.strip(deckIndex(d)).setEqDb(b == "low" ? fdj::ChannelStrip::Low : b == "mid" ? fdj::ChannelStrip::Mid : fdj::ChannelStrip::High, v); }
        else if (cmd == "kill")   { std::string b, o; in >> b >> o; eng.strip(deckIndex(d)).setEqKill(b == "low" ? fdj::ChannelStrip::Low : b == "mid" ? fdj::ChannelStrip::Mid : fdj::ChannelStrip::High, o != "off"); }
        else if (cmd == "filter") { float v; in >> v; eng.strip(deckIndex(d)).setFilter(v); }
        else if (cmd == "trim")   { float v; in >> v; eng.strip(deckIndex(d)).setTrimDb(v); }
        else if (cmd == "fader")  { float v; in >> v; eng.strip(deckIndex(d)).setFader(v); }
        else if (cmd == "pfl")    { std::string o; in >> o; eng.strip(deckIndex(d)).setCue(o != "off"); }
        else std::cout << "?\n";
    }
    eng.stop();
    return 0;
}
