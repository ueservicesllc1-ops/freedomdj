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
        std::getline(ss, m.comment, '\t');
        std::string mutesS;
        std::getline(ss, mutesS);
        try {
            if (!bpmS.empty()) m.bpm = std::stod(bpmS);
            if (!fbS.empty())  m.firstBeatSec = std::stod(fbS);
            if (!durS.empty()) m.durationSec = std::stod(durS);
            if (!cntS.empty()) m.playCount = std::stoi(cntS);
            if (!ratS.empty()) m.rating = std::clamp(std::stoi(ratS), 0, 5);
        } catch (...) {}
        // Parse muteRegions: "s1-e1;s2-e2"
        if (!mutesS.empty()) {
            std::istringstream ms(mutesS);
            std::string tok;
            while (std::getline(ms, tok, ';')) {
                double a = 0, b = 0;
                if (std::sscanf(tok.c_str(), "%lf-%lf", &a, &b) == 2 && b > a)
                    m.muteRegions.push_back({a, b});
            }
        }
        if (!m.path.empty()) tracks_[m.path] = std::move(m);
    }

    // Load playlists file alongside db
    playlists_.clear();
    std::ifstream pin(dbPath_ + ".lists");
    if (pin) {
        std::string pline;
        while (std::getline(pin, pline)) {
            if (pline.empty()) continue;
            size_t tab = pline.find('\t');
            if (tab == std::string::npos) continue;
            std::string name = pline.substr(0, tab);
            std::string trk = pline.substr(tab + 1);
            auto it = std::find_if(playlists_.begin(), playlists_.end(), [&](const Playlist& p) { return p.name == name; });
            if (it == playlists_.end()) { playlists_.push_back({name, {trk}}); }
            else if (!trk.empty()) { it->tracks.push_back(trk); }
        }
    }
    if (playlists_.empty()) playlists_.push_back({"Favorites", {}});
}

void Library::save() const {
    if (dbPath_.empty()) return;
    std::ofstream out(dbPath_, std::ios::trunc);
    if (!out) return;
    out << "# FreedomDJ Library v2\n";
    for (const auto& [k, m] : tracks_) {
        out << sanitize(m.path) << '\t' << m.bpm << '\t' << m.firstBeatSec << '\t'
            << m.durationSec << '\t' << sanitize(m.key) << '\t' << sanitize(m.camelot) << '\t'
            << m.playCount << '\t' << m.rating << '\t' << sanitize(m.comment) << '\t';
        for (size_t i = 0; i < m.muteRegions.size(); ++i) {
            if (i > 0) out << ';';
            out << m.muteRegions[i].startSec << '-' << m.muteRegions[i].endSec;
        }
        out << '\n';
    }
    std::ofstream pout(dbPath_ + ".lists", std::ios::trunc);
    if (pout) {
        for (const auto& pl : playlists_) {
            if (pl.tracks.empty()) pout << sanitize(pl.name) << "\t\n";
            for (const auto& t : pl.tracks) pout << sanitize(pl.name) << '\t' << sanitize(t) << '\n';
        }
    }
}

void Library::createPlaylist(const std::string& name) {
    if (name.empty()) return;
    for (const auto& p : playlists_) if (p.name == name) return;
    playlists_.push_back({name, {}});
    save();
}

void Library::addToPlaylist(int idx, const std::string& path) {
    if (idx < 0 || idx >= int(playlists_.size()) || path.empty()) return;
    auto& ts = playlists_[idx].tracks;
    if (std::find(ts.begin(), ts.end(), path) == ts.end()) {
        ts.push_back(path);
        save();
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
