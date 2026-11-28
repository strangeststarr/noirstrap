#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "Util.h"

// Link to the "Noirstrap Music Link" browser extension (extension/ folder, embedded in the exe).
// The extension runs inside the user's own YouTube Music or Spotify tab, reads the queue and the playlists
// in the sidebar, and plays what Noirstrap asks. They talk over a WebSocket on 127.0.0.1 that
// only accepts that extension's origin. No passwords, cookies or tokens pass through Noirstrap.
namespace browserlink {

constexpr const char* kExtensionId = "kmibhbdiomjigaggnhkinjjidbcenajh";

struct QItem { int index = 0; std::string id, title, artist, dur, thumb; bool cur = false; };
struct Playlist { std::string id, title, sub; };
struct Tab {
    int64_t key = 0;               // connection + browser tab id
    std::string browser;           // "Opera GX", "Chrome", "Edge"...
    std::string site;              // "ytmusic" or "spotify"
    bool queueOpen = true;         // Spotify only lists "Up next" while its queue panel is open
    const char* SiteName() const { return site == "spotify" ? "Spotify" : "YouTube Music"; }
    std::vector<QItem> queue;
    std::vector<Playlist> playlists;
    double updated = 0;            // media::Now() of the last report
};
struct State {
    bool listening = false;
    int port = 0;
    int connections = 0;
    std::vector<Tab> tabs;
};

void Start();
void Stop();
State Get();

void PlayQueue(int64_t tab, int index, const std::string& videoId);
void PlayPlaylist(int64_t tab, const std::string& playlistId, bool shuffle = false);
void OpenQueue(int64_t tab);       // Spotify: open its queue panel so "Up next" can be read

// Writes the extension's files to %LOCALAPPDATA%\Noirstrap\MusicLink (for "Load unpacked").
bool WriteExtension(fs::path& dir, std::string& err);

}
