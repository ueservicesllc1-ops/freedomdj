// Freedom DJ - GPL-3.0-or-later
#include "library/library.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace fdj {

namespace {
std::string sanitize(std::string s) {
    for (char& c : s) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return s;
}
}

void Library::load(const std::string& dbPath) {
    dbPath_ = dbPath;
    tracks_.clear();
    std::ifstream in(dbPath_);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        TrackMeta m;
        std::string bpmS, fbS, durS, cntS, ratS;
        if (!std::getline(ss, m.path, '\t')) continue;
        std::getline(ss, bpmS, '\t');
        std::getline(ss, fbS, '\t');
        std::getline(ss, durS, '\t');
        std::getline(ss, m.key, '\t');
        std::getline(ss, m.camelot, '\t');
        std::getline(ss, cntS, '\t');
        std::getline(ss, ratS, '\t');
        std::getline(ss, m.comment);
        try {
            if (!bpmS.empty()) m.bpm = std::stod(bpmS);
            if (!fbS.empty())  m.firstBeatSec = std::stod(fbS);
            if (!durS.empty()) m.durationSec = std::stod(durS);
            if (!cntS.empty()) m.playCount = std::stoi(cntS);
            if (!ratS.empty()) m.rating = std::clamp(std::stoi(ratS), 0, 5);
        } catch (...) {}
        if (!m.path.empty()) tracks_[m.path] = std::move(m);
    }
}

void Library::save() const {
    if (dbPath_.empty()) return;
    std::ofstream out(dbPath_, std::ios::trunc);
    if (!out) return;
    out << "# FreedomDJ Library v1\n";
    for (const auto& [k, m] : tracks_) {
        out << sanitize(m.path) << '\t' << m.bpm << '\t' << m.firstBeatSec << '\t'
            << m.durationSec << '\t' << sanitize(m.key) << '\t' << sanitize(m.camelot) << '\t'
            << m.playCount << '\t' << m.rating << '\t' << sanitize(m.comment) << '\n';
    }
}

const TrackMeta* Library::find(const std::string& path) const {
    auto it = tracks_.find(path);
    return it == tracks_.end() ? nullptr : &it->second;
}

TrackMeta& Library::upsert(const std::string& path) {
    auto& m = tracks_[path];
    if (m.path.empty()) m.path = path;
    return m;
}

void Library::recordPlayed(const std::string& path) {
    if (path.empty()) return;
    auto& m = upsert(path);
    m.playCount++;
    if (history_.empty() || history_.front() != path) {
        history_.insert(history_.begin(), path);
        if (history_.size() > 200) history_.resize(200);
    }
    save();
}

} // namespace fdj
