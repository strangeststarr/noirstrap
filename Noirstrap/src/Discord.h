#pragma once
#include <string>

// Discord Rich Presence over Discord's local IPC pipe (no SDK).
// The game a client is in comes from that client's own Roblox log file; with several
// clients open, the presence follows the one that was focused last.
namespace discord {

// Noirstrap's Discord application (the name after "Playing" and the icon come from it).
constexpr const char* kAppId = "1575637572514742403";

void Start();
void Stop();

enum class State { Off, DiscordClosed, Connected, Rejected };
State GetState();
std::string Describe();   // one-line status for the Settings page

// Diagnostics (hidden command-line flags)
void SelfTest(const std::wstring& logPath);
void HandshakeTest(const std::string& appId);

}
