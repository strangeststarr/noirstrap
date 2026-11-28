# Security

**Safe downloads. Zero worries. Just play.**

## Only download Noirstrap from this GitHub page

Noirstrap is only released here, on this repository's **Releases** page.
Copies on other websites, re-uploads, forks and files linked from YouTube videos are not made by the developer and can contain malware. If you got Noirstrap anywhere else, delete it and download it again from here.

## Check your copy

Every release lists the **SHA-256 fingerprint** of `Noirstrap.exe`. Check your file with Windows itself, in Command Prompt or PowerShell, from the folder the exe is in:

```
certutil -hashfile Noirstrap.exe SHA256
```

The result must match the fingerprint on the release page. If it doesn't, your copy was changed by someone else: delete it.

Noirstrap also shows a fingerprint in **Settings › About**, but don't rely on that number alone: a tampered copy runs someone else's code and could display a fake one. The `certutil` check can't be faked, because Windows reads the file directly. (Settings › About has a **Copy command** button with the exact path filled in.)

## What Noirstrap never does

- Never asks for your Roblox password and never reads your cookies or account.
- Only talks to Roblox's own servers (plus ipinfo.io for the server's city, which gets only the game server's address).
- Never changes your antivirus settings.

## Antivirus warnings

Noirstrap isn't code-signed, and it does things antivirus software watches closely (multi-instance lock, screen filters, overlays, replays). Microsoft Defender can flag it by mistake. Only add an exclusion for a copy you downloaded from this page and whose fingerprint matches.

## Reporting a problem

Found a security issue? Open an issue on this repository (for something sensitive, ask for a private contact first).

---

Copyright © 2026 Noirstrap. All rights reserved. Noirstrap is not affiliated with Roblox Corporation.
