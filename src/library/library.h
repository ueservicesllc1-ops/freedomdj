// Freedom DJ - GPL-3.0-or-later
// Persistent track metadata cache (BPM, Key, Camelot, Duration, Rating, Play Count, Comment) + Play History.
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

namespace fdj {

struct MuteRegion {
    double startSec = 0.0;
    double endSec = 0.0;
};

struct TrackMeta {
    std::string path;
    double bpm = 0.0;
    double firstBeatSec = 0.0;
    double durationSec = 0.0;
    std::string key;
    std::string camelot;
    int playCount = 0;
    int rating = 0; // 0..5 stars
    std::string comment;
    std::vector<MuteRegion> muteRegions; // non-destructive Track Cleaner edits
};

struct Playlist {
    std::string name;
    std::vector<std::string> tracks;
};

class Library {
public:
    void load(const std::string& dbPath);
    void save() const;

    const TrackMeta* find(const std::string& path) const;
    TrackMeta& upsert(const std::string& path);
    void recordPlayed(const std::string& path);
    const std::vector<std::string>& history() const { return history_; }
    const std::unordered_map<std::string, TrackMeta>& all() const { return tracks_; }

    // Playlists ("My Lists")
    std::vector<Playlist>& playlists() { return playlists_; }
    const std::vector<Playlist>& playlists() const { return playlists_; }
    void createPlaylist(const std::string& name);
    void addToPlaylist(int idx, const std::string& path);

private:
    std::string dbPath_;
    std::unordered_map<std::string, TrackMeta> tracks_;
    std::vector<std::string> history_;
    std::vector<Playlist> playlists_;
};

} // namespace fdj
