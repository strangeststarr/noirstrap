#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>

// Now-playing info from Windows' media controls (the same thing the volume flyout shows):
// Spotify, YouTube Music / YouTube / SoundCloud in Chrome, Edge or Firefox, Apple Music,
// Media Player... Nothing logs in anywhere: apps publish this to Windows themselves.
// Windows doesn't expose queues or playlists, so there is no "up next" list; History is
// what played while Noirstrap was running.
namespace media {

struct Session {
    std::string key;            // stable id: app id + occurrence
    std::string appId;          // SourceAppUserModelId
    std::string app;            // "Spotify", "Chrome", "YouTube Music"...
    std::string title, artist, album;
    bool playing = false, paused = false;
    double pos = 0, dur = 0;    // seconds; pos was true at `stamp`
    double stamp = 0;           // media::Now() when pos was read
    bool canPlayPause = false, canNext = false, canPrev = false, canSeek = false;
    bool canShuffle = false, canRepeat = false;
    bool shuffle = false; int repeat = 0;   // 0 off, 1 track, 2 list
    uint64_t art = 0;           // key into GetArt (0 = none yet)
    float volume = -1;          // app's mixer volume 0..1 (-1 = no audio session found)
    float peak = 0;             // current audio level 0..1
    bool current = false;       // what Windows considers the active session

    double Position(double now) const {   // interpolated
        double p = pos + (playing ? now - stamp : 0);
        return dur > 0 ? std::min(std::max(p, 0.0), dur) : std::max(p, 0.0);
    }
};

struct Track { std::string title, artist, app; uint64_t art = 0; };

struct Snapshot {
    bool available = false;     // Windows media controls API reachable
    std::vector<Session> sessions;
    std::vector<Track> history; // newest first
    float robloxVolume = -1, robloxPeak = 0;
};

void Start();
void Stop();
void Shutdown();               // app exit: also stops the image downloader (game icons use it too)
void SetFast(bool on);          // panel open: poll quickly (timeline, meters)
Snapshot Get();
double Now();                   // seconds, steady clock

struct Art { int w = 0, h = 0; std::vector<uint8_t> rgba; int bw = 0, bh = 0; std::vector<uint8_t> blur; };
bool GetArt(uint64_t key, Art& out);
uint64_t UrlArtKey(const std::string& url);     // key GetArt will use for this image URL
void RequestUrlArt(const std::string& url);      // download + decode in the background (once)

enum class Cmd { PlayPause, Next, Prev, Seek, Shuffle, Repeat, Volume, RobloxVolume };
void Send(const std::string& sessionKey, Cmd c, double arg = 0);

}
