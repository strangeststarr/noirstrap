<p align="center">
  <img src="Noirstrap/res/discord-icon.png" width="128" alt="Noirstrap icon">
</p>

<h1 align="center">Noirstrap</h1>

<p align="center">
  <b>The Roblox bootstrapper that does it all, in black and white.</b><br>
  Multi-instance, FPS unlock, overlays, filters, replays, themes. One small exe, nothing to install.
</p>

<p align="center">
  <a href="https://github.com/strangeststarr/noirstrap/releases/latest"><b>Download the latest release</b></a>
</p>

<p align="center">
  <img src="docs/screenshots/start-menu.png" width="600" alt="Noirstrap start menu">
</p>

## Why Noirstrap

Most bootstrappers launch Roblox and stop there. Noirstrap launches it, then stays useful while you play.
It runs several accounts at once, unlocks your frame rate, puts your stats, a crosshair and a stopwatch
over the game, fixes dark games with one key, and saves the last 30 seconds when something good happens.
All of it lives in one app, and none of it touches the game itself: no injection, no hooks, just separate windows drawn on top.

And it looks good doing it. Everything is designed from scratch, down to the animations.

### Why the name

*Noir* is French for black, as in film noir: black and white, high contrast, a bit of style.
That's the whole look of the app, so it got a French name to match.

## What's inside

**Launching**
- Multi-instance: run as many Roblox clients as you want, each on its own account
- Your games list with quick play, rejoin and same-server joins
- Roblox installs and updates itself in the background, so launches never wait

**Performance**
- FPS unlock with presets or your own cap
- Graphics tweaks through Roblox's allowed Fast Flags, plus a one-click Potato mode
- Lower priority and less RAM for clients in the background

**In game**
- Stats overlay: CPU, GPU, RAM, temperatures and a usage graph
- Crosshair, a stopwatch or countdown timer (F1 to start, pause and reset) and a music panel
- Screen filters like NVIDIA's, switched live with Alt + X
- Instant replays and anti-AFK

**Make it yours**
- Themes from pure black and white to light mode and colour, or your own palette
- Animation sets: intros, entrances and backgrounds
- Cursor and font mods, English and Spanish

## Screenshots

| | |
|---|---|
| ![Home](docs/screenshots/home.png) | ![Performance](docs/screenshots/performance.png) |
| ![Filters](docs/screenshots/filters.png) | ![Overlay](docs/screenshots/overlay.png) |

![Themes](docs/screenshots/themes.png)

## Download

Only download Noirstrap from this repository's **[Releases](https://github.com/strangeststarr/noirstrap/releases)** page,
and check the SHA-256 fingerprint listed there. See [SECURITY.md](SECURITY.md).

Run `Noirstrap.exe` and it installs itself. Windows 10 and 11.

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
