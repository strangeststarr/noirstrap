#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <functional>

// Small notification cards shown over the Roblox window (bottom right): the server you joined,
// "connection lost, reconnecting", "clip saved". A separate always-on-top window that never
// takes focus, so the game keeps keyboard and mouse.
namespace card {

enum Kind { kServer = 1, kReconnect = 2, kReplay = 3, kInfo = 4, kCrash = 5 };

struct Spec {
    int kind = kInfo;
    std::string title, body, sub;        // UTF-8, already translated
    std::string iconUrl;                 // optional square image (downloaded by the card)
    std::vector<std::string> buttons;    // up to 3, first is the primary one
    std::function<void(int)> onButton;   // runs on the card thread; -1 = timed out / dismissed
    int seconds = 7;                     // auto-hide (paused while the mouse is over it)
    int countdown = 0;                   // > 0: "%d" in `body` counts down, then button 0 fires
    HWND anchor = nullptr;               // window to sit in (default: foreground Roblox)
};

void Start();
void Stop();
void Show(const Spec& s);                // replaces a card of the same kind
void Dismiss(int kind);
void Preview(const Spec& s, const std::wstring& png);   // test: render to a PNG, never shown

}
