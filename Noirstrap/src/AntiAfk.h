#pragma once
#include <windows.h>
#include <string>

// Anti-AFK (opt-in, Settings): for games where being AFK is part of the game. Presses keys in ONE
// Roblox window, the one it was started in, and only while that window is in front: switch to
// anything else and it lets go of every key and pauses until you're back. Two patterns:
//   circle - holds Left + Up so the character walks in circles
//   W + S  - presses W, waits, presses S, waits (hold time and interval are adjustable)
// "Keep it going" (opt-in): while you use other windows, every few minutes it brings the Roblox window
// up for about a second, moves, and gives focus straight back (Roblox ignores keys it isn't focused for).
// It doesn't read or change the game; it's the same as someone pressing those keys.
namespace afk {

enum class State { Off, Running, Paused, Background };   // Background: you're elsewhere, it nudges the window every few minutes

void Start();                // worker thread (idle until Begin)
void Stop();                 // releases any held key
void Begin(HWND robloxWindow);
void End();
State GetState();
HWND Target();
void PreviewBadge(const std::wstring& png);   // test: the on-screen badge, rendered to a PNG
int SecondsToNudge();        // Background: seconds until the next nudge (-1 otherwise)
bool WaitingForQuiet();      // Background: a nudge is due but you're busy, so it waits
bool Visiting();             // it brought a client up for a moment (nudge / other clients), or did so in the last second

}
