# Noirstrap

A black and white Roblox bootstrapper for Windows.

- Multi-instance, FPS unlock, graphics and performance tweaks
- Overlays drawn over the game (nothing is injected): stats, crosshair, speedrun timer, music panel
- Anti-AFK, instant replays, screen filters, cursor and font mods
- Themes and animation sets

## Download

Only download Noirstrap from this repository's **[Releases](https://github.com/strangeststarr/noirstrap/releases)** page,
and check the SHA-256 fingerprint listed there. See [SECURITY.md](SECURITY.md).

## Build

Visual Studio 2026 (MSVC, C++20), Windows 10/11 SDK. All libraries are in `Noirstrap/third_party`, nothing to install.

```
MSBuild Noirstrap/Noirstrap.vcxproj -p:Configuration=Release -p:Platform=x64
```

The exe ends up in `Noirstrap/bin/Release`.

## Licence

Source available, **all rights reserved**. You can read it and build it for yourself, but not
republish or redistribute it, changed or not. See [LICENSE](LICENSE).
Third-party code and fonts keep their own licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Noirstrap is not affiliated with Roblox Corporation.
