#pragma once
#include <windows.h>
#include <string>
struct ID3D11Device;
struct ID3D11DeviceContext;

// Minimized music player: a small always-on-top card over Roblox (top right by default) that
// never takes focus, so the game keeps playing while you press its buttons. It's a per-pixel
// transparent layered window with its own ImGui context, rendered offscreen and copied in.
// The arrow opens a side drawer (Up next / Playlists) that unfolds away from the screen edge.
namespace mini {

void Init(ID3D11Device* dev, ID3D11DeviceContext* ctx);
void Shutdown();

void Open();
void Close();
bool Active();          // opened (shown whenever Roblox is in front)
bool Shown();           // actually on screen right now
void ToggleDrawer();
bool DrawerOpen();

void Frame();           // main loop, every iteration
void SetPreview(const std::wstring& bmpPath, bool drawer);   // test: render offscreen into a BMP

}
