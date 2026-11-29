#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <cstdint>
#include "Config.h"

// What each Roblox client is doing, read from that client's own log file (no injection):
// which game and server it joined, when it left, and why it lost connection.
// Feeds Discord presence, game history, the server card, auto-reconnect, per-game profiles
// and the instance manager.
namespace games {

struct Client {
    DWORD pid = 0;
    bool inGame = false;
    uint64_t placeId = 0, universeId = 0;
    std::string jobId;              // server instance id
    std::string serverIp;           // public UDMUX address
    int64_t joinedAt = 0;           // unix seconds
    int64_t startedAt = 0;          // client process start, unix seconds
};

struct Info { std::string name, creator, icon; bool done = false; };
struct Server { std::string city, region, country; bool done = false; };

struct Played {
    uint64_t universeId = 0, placeId = 0;
    std::string name, creator, icon;
    int64_t lastPlayed = 0;         // unix seconds
    int64_t seconds = 0;            // total time in game
    int sessions = 0;
    bool favorite = false;
    std::string lastJob;            // last server, for "rejoin"
};

struct Week { int64_t seconds = 0; std::vector<int64_t> perDay; uint64_t topUniverse = 0; int64_t topSeconds = 0; };

void Start();
void Stop();

std::vector<Client> Clients();
bool ClientFor(DWORD pid, Client& out);
DWORD LastFocused();                         // the client the user was last in (0 = none)
Info GameInfo(uint64_t universe);            // cached; fetched in the background
Server ServerInfo(const std::string& ip);    // cached; fetched in the background

std::vector<Played> History();               // most recent first
Week ThisWeek();
void SetFavorite(uint64_t universe, bool on);
void Forget(uint64_t universe);
void ClearHistory();

// Per-game profile of the game the user is playing right now (focused client, else last focused).
bool ActiveProfile(GameProfile& out, uint64_t* universe = nullptr);
uint64_t UniverseOfPlace(uint64_t place);    // blocking lookup (cached)

std::string PlayUri(uint64_t placeId, const std::string& jobId = {});
std::string InviteLink(uint64_t placeId, const std::string& jobId);

// Auto-reconnect waiting on its countdown (shown on the card): cancel it.
void CancelReconnect();

// Alt+R: the focused client rejoins its server (or, with none in front, the last server played).
void RejoinNow();

// --games-selftest <log>: replay a log through the parser (results in noirstrap.log)
void SelfTest(const std::wstring& log);

}
