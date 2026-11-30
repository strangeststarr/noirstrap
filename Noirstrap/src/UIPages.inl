// Included by UI.cpp (uses its static helpers). Games, Instances, Replay, Mods, crosshair settings,
// the developer notice, and the bits they share.

static ImTextureID ArtTex(uint64_t key, bool blur);
static ID3D11ShaderResourceView* MakeTex(int w, int h, const uint8_t* rgba);

// ------------------------------------------------------------------ small shared helpers
static float BtnW(const char* label, float minW) { return std::max(minW, Measure(F.semi, F.semi->LegacySize, label).x + 32 * S); }
static std::string Dur(int64_t s) {
    char b[32];
    if (s >= 3600) snprintf(b, sizeof b, "%lldh %02lldm", (long long)(s / 3600), (long long)(s / 60 % 60));
    else if (s >= 60) snprintf(b, sizeof b, "%lldm", (long long)(s / 60));
    else snprintf(b, sizeof b, "%llds", (long long)s);
    return b;
}

static std::string Ago(int64_t unix) {
    int64_t d = (int64_t)time(nullptr) - unix;
    char b[64];
    if (d < 90) return T("just now");
    if (d < 3600) { snprintf(b, sizeof b, T("%d min ago"), (int)(d / 60)); return b; }
    if (d < 86400) { snprintf(b, sizeof b, T("%d h ago"), (int)(d / 3600)); return b; }
    if (d < 2 * 86400) return T("yesterday");
    snprintf(b, sizeof b, T("%d days ago"), (int)(d / 86400));
    return b;
}

static ImTextureID IconTex(const std::string& url) {
    if (url.empty()) return 0;
    media::RequestUrlArt(url);
    return ArtTex(media::UrlArtKey(url), false);
}

// Rounded square picture (game icon), or a letter tile while it loads.
static void IconTile(ImDrawList* dl, ImVec2 a, float sz, ImTextureID tex, const std::string& name) {
    ImVec2 b(a.x + sz, a.y + sz);
    if (tex) dl->AddImageRounded(tex, a, b, ImVec2(0, 0), ImVec2(1, 1), A(C_WHITE), 10 * S);
    else {
        dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, 18)), 10 * S);
        std::string l = name.empty() ? "?" : name.substr(0, 1);
        ImVec2 ts = MeasureRaw(F.semi, F.semi->LegacySize * 1.2f, l.c_str());
        TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.2f, ImVec2(a.x + (sz - ts.x) / 2, a.y + (sz - ts.y) / 2), C_DIM, l.c_str());
    }
    dl->AddRect(a, b, A(IM_COL32(255, 255, 255, 26)), 10 * S);
}

static bool PickFile(const wchar_t* title, const std::vector<COMDLG_FILTERSPEC>& filters, std::wstring& out, bool folder = false) {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
    DWORD o = 0; d->GetOptions(&o);
    d->SetOptions(o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : 0));
    d->SetTitle(util::Widen(T(util::Narrow(title))).c_str());
    if (!folder && !filters.empty()) d->SetFileTypes((UINT)filters.size(), filters.data());
    bool ok = false;
    if (SUCCEEDED(d->Show(app::g_hwnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { out = p; ok = true; CoTaskMemFree(p); }
            it->Release();
        }
    }
    d->Release();
    return ok;
}

static void RecycleFile(const fs::path& p) {
    std::wstring from = p.wstring(); from.push_back(L'\0');
    SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&op);
}

static void StatusDot(bool on, bool pulse = false) {
    ImVec2 dp = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float pl = pulse ? 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f) : 0.f;
    if (pulse) dl->AddCircleFilled(ImVec2(dp.x + 5 * S, dp.y + 10 * S), (4 + 3 * pl) * S, A(IM_COL32(255, 255, 255, (int)(40 * pl))), 16);
    dl->AddCircleFilled(ImVec2(dp.x + 5 * S, dp.y + 10 * S), 4 * S, A(on ? C_WHITE : C_FAINT), 16);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * S);
}

// ------------------------------------------------------------------ per-game profile editor
static void ProfileEditor(Config& c, uint64_t universe, const std::string& name) {
    std::string key = std::to_string(universe);
    bool exists = c.games.profiles.count(key) > 0;
    GameProfile& p = c.games.profiles[key];
    if (!exists) { p.name = name; p.enabled = true; }
    if (!name.empty()) p.name = name;
    ImGui::PushID(key.c_str());
    ToggleRow("Use these settings in this game", "Switches automatically while you're playing it, and back when you leave.", &p.enabled);
    float lw = 130;
    ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "Filter"); ImGui::SameLine(lw * S);
    ImGui::SetNextItemWidth(260 * S);
    std::string cur = p.filter.empty() ? T("Keep my filter") : p.filter == "Off" ? T("Off") : p.filter;
    if (ImGui::BeginCombo("##pf", cur.c_str())) {
        if (ImGui::Selectable(T("Keep my filter"), p.filter.empty())) { p.filter.clear(); Dirty(); }
        if (ImGui::Selectable(T("Off"), p.filter == "Off")) { p.filter = "Off"; Dirty(); }
        for (auto& f : c.filters) {
            if (f.name == "Off") continue;
            if (ImGui::Selectable(f.name.c_str(), p.filter == f.name)) { p.filter = f.name; Dirty(); }
        }
        ImGui::EndCombo();
    }
    const char* k3[] = { "Keep", "Off", "On" }; const int v3[] = { -1, 0, 1 };
    ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "Crosshair"); ImGui::SameLine(lw * S);
    Segmented("pcross", &p.crosshair, k3, v3, 3);
    const char* k4[] = { "Keep", "Hide", "Show" };
    ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "Stats overlay"); ImGui::SameLine(lw * S);
    Segmented("pov", &p.overlay, k4, v3, 3);
    const char* kf[] = { "Keep", "60", "120", "144", "240", "Uncapped" }; const int vf[] = { -1, 60, 120, 144, 240, 0 };
    ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "FPS cap"); ImGui::SameLine(lw * S);
    Segmented("pfps", &p.fpsCap, kf, vf, 6);
    Text(F.tiny, C_FAINT, "The FPS cap is used when you launch straight into this game with no other client open.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    if (Button("Remove profile", ImVec2(0, 38 * S), Btn::Ghost)) { c.games.profiles.erase(key); Dirty(); }
    ImGui::PopID();
}

// ------------------------------------------------------------------ Games
// Which row has its profile editor open. A game can be in Playing now and in a list at the same time
// (or on two clients), so the key is the row, not just the game.
static std::string g_profileOpen;

static void GameRow(Config& c, const games::Played& g, float w, bool live) {
    ImGui::PushID((int)(g.universeId & 0x7fffffff));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 64 * S;
    // The row is only a hover highlight; the buttons drawn over it must get the clicks.
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
    float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(IM_COL32(255, 255, 255, (int)(8 + 10 * hv))), 12 * S);
    IconTile(dl, ImVec2(p.x + 8 * S, p.y + 8 * S), 48 * S, IconTex(g.icon), g.name);
    std::string name = g.name.empty() ? Fmt1("Game %s", std::to_string(g.universeId)) : g.name;
    float textW = w - 64 * S - 330 * S;
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(p.x + 68 * S, p.y + 12 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, name, textW).c_str());
    std::string sub = live ? std::string(T("Playing now")) : Ago(g.lastPlayed);
    if (g.seconds > 0) sub += "  ·  " + Dur(g.seconds) + " " + T("played");
    if (!g.creator.empty()) sub += "  ·  " + std::string(T("by")) + " " + g.creator;
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + 68 * S, p.y + 36 * S), live ? C_TEXT : C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, sub, textW).c_str());
    bool hasProf = c.games.profiles.count(std::to_string(g.universeId)) && c.games.profiles[std::to_string(g.universeId)].enabled;
    if (hasProf) {
        ImVec2 ns = MeasureRaw(F.semi, F.semi->LegacySize, name.c_str());
        float bx = p.x + 68 * S + std::min(ns.x, textW) + 10 * S;
        const char* tag = T("PROFILE");
        ImVec2 ts = MeasureRaw(F.tiny, F.tiny->LegacySize * 0.85f, tag);
        dl->AddRect(ImVec2(bx, p.y + 13 * S), ImVec2(bx + ts.x + 12 * S, p.y + 31 * S), A(IM_COL32(255, 255, 255, 90)), 6 * S);
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize * 0.85f, ImVec2(bx + 6 * S, p.y + 15 * S), C_TEXT, tag);
    }

    // buttons, right side
    float bx = p.x + w - 8 * S;
    auto btn = [&](const char* label, float bw, Btn kind) {
        bw = BtnW(label, bw);
        bx -= bw;
        ImGui::SetCursorScreenPos(ImVec2(bx, p.y + (h - 38 * S) / 2));
        bool r = Button(label, ImVec2(bw, 38 * S), kind);
        bx -= 6 * S;
        return r;
    };
    // star (favorite)
    {
        bx -= 38 * S;
        ImVec2 sp(bx, p.y + (h - 38 * S) / 2);
        ImGui::SetCursorScreenPos(sp);
        if (ImGui::InvisibleButton("fav", ImVec2(38 * S, 38 * S))) games::SetFavorite(g.universeId, !g.favorite);
        bool sh = ImGui::IsItemHovered();
        if (sh) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s", T(g.favorite ? "Remove from favorites" : "Add to favorites")); }
        ImVec2 c0(sp.x + 19 * S, sp.y + 19 * S);
        ImVec2 pts[10];
        for (int i = 0; i < 10; ++i) {
            float a = (-90 + i * 36) * 3.14159265f / 180, r = (i % 2 ? 4.2f : 9.f) * S;
            pts[i] = ImVec2(c0.x + std::cos(a) * r, c0.y + std::sin(a) * r);
        }
        if (g.favorite) dl->AddConcavePolyFilled(pts, 10, A(C_WHITE));
        else dl->AddPolyline(pts, 10, A(sh ? C_TEXT : C_FAINT), ImDrawFlags_Closed, 1.5f * S);
        bx -= 6 * S;
    }
    // While this game is being played, its profile lives on the Playing now card instead (one button per game).
    const std::string key = "row:" + std::to_string(g.universeId);
    if (live && g_profileOpen == key) g_profileOpen.clear();
    {   // desktop shortcut that launches straight into this game
        bx -= 38 * S;
        ImVec2 sp(bx, p.y + (h - 38 * S) / 2);
        ImGui::SetCursorScreenPos(sp);
        bool clicked = ImGui::InvisibleButton("pin", ImVec2(38 * S, 38 * S));
        bool sh = ImGui::IsItemHovered();
        if (sh) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s", T("Add a desktop shortcut")); }
        ImU32 col = A(sh ? C_TEXT : C_FAINT);
        ImVec2 c0(sp.x + 19 * S, sp.y + 19 * S);
        // little monitor with an arrow: "to the desktop"
        dl->AddRect(ImVec2(c0.x - 8 * S, c0.y - 7 * S), ImVec2(c0.x + 8 * S, c0.y + 4 * S), col, 2 * S, 0, 1.5f * S);
        dl->AddLine(ImVec2(c0.x - 4 * S, c0.y + 8 * S), ImVec2(c0.x + 4 * S, c0.y + 8 * S), col, 1.5f * S);
        dl->AddLine(ImVec2(c0.x, c0.y + 4 * S), ImVec2(c0.x, c0.y + 8 * S), col, 1.5f * S);
        dl->AddLine(ImVec2(c0.x - 3 * S, c0.y - 1 * S), ImVec2(c0.x + 3 * S, c0.y - 1 * S), col, 1.5f * S);
        dl->AddLine(ImVec2(c0.x + 1 * S, c0.y - 3.5f * S), ImVec2(c0.x + 3.5f * S, c0.y - 1 * S), col, 1.5f * S);
        dl->AddLine(ImVec2(c0.x + 1 * S, c0.y + 1.5f * S), ImVec2(c0.x + 3.5f * S, c0.y - 1 * S), col, 1.5f * S);
        if (clicked && g.placeId) {
            std::string nm = name, uri = games::PlayUri(g.placeId), icon = g.icon;
            std::thread([nm, uri, icon] {   // the icon is downloaded, so off the UI thread
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                std::string png, err;
                if (!icon.empty()) http::Get(icon, png);
                bool ok = setup::MakeGameShortcut(nm, uri, png, err);
                CoUninitialize();
                ToastLater(ok ? Fmt1("Shortcut to %s added to your desktop", nm) : err);
            }).detach();
        }
        bx -= 6 * S;
    }
    if (!live && btn(g_profileOpen == key ? "Done" : "Profile", 84 * S, Btn::Ghost))
        g_profileOpen = g_profileOpen == key ? std::string() : key;
    bool recentServer = !g.lastJob.empty() && (int64_t)time(nullptr) - g.lastPlayed < 3 * 3600 && !live;
    if (recentServer && btn("Rejoin", 84 * S, Btn::Ghost)) { launcher::Queue(games::PlayUri(g.placeId, g.lastJob)); Toast("Rejoining your last server"); }
    if (!live && btn("Play", 76 * S, Btn::Primary)) { launcher::Queue(games::PlayUri(g.placeId)); Toast(Fmt1("Launching %s", name)); }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 6 * S));
    ImGui::Dummy(ImVec2(0, 0));
    if (g_profileOpen == key) {
        ImGui::Indent(12 * S);
        ImGui::Dummy(ImVec2(0, 2 * S));
        ProfileEditor(c, g.universeId, g.name);
        ImGui::Unindent(12 * S);
        ImGui::Dummy(ImVec2(0, 8 * S));
    }
    ImGui::PopID();
}

static void PageGames(Config& c, const sysmon::Snapshot& s) {
    PageHeader("Games", "What you've played, your favorites, per-game settings and what happens when you join a server.");
    auto hist = games::History();
    auto clients = games::Clients();

    // ---- live: what each client is in right now
    std::vector<games::Client> inGame;
    for (auto& cl : clients) if (cl.inGame && cl.universeId) inGame.push_back(cl);
    if (!inGame.empty()) {
        BeginCard("now", "PLAYING NOW");
        for (auto& cl : inGame) {
            ImGui::PushID((int)cl.pid);
            games::Info gi = games::GameInfo(cl.universeId);
            games::Server sv = games::ServerInfo(cl.serverIp);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            float w = ImGui::GetContentRegionAvail().x;
            IconTile(dl, p, 72 * S, IconTex(gi.icon), gi.name);
            std::string name = gi.name.empty() ? T("Loading...") : gi.name;
            TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.15f, ImVec2(p.x + 88 * S, p.y + 4 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize * 1.15f, name, w - 400 * S).c_str());
            std::string where = sv.done ? (sv.city.empty() ? std::string(T("Unknown region")) : sv.city + (sv.region.empty() || sv.region == sv.city ? "" : ", " + sv.region) + (sv.country.empty() ? "" : ", " + sv.country))
                                        : std::string(T("Finding the server..."));
            int idx = 0; for (auto& r : s.roblox) if (r.pid == cl.pid) idx = r.index;
            char line[256]; snprintf(line, sizeof line, "%s  ·  %s %s  ·  %s", where.c_str(), T("in game for"), Dur(time(nullptr) - cl.joinedAt).c_str(),
                                     (std::string(T("client")) + " #" + std::to_string(idx)).c_str());
            TextAtRaw(dl, F.body, F.body->LegacySize, ImVec2(p.x + 88 * S, p.y + 34 * S), C_DIM, Ellipsize(F.body, F.body->LegacySize, line, w - 400 * S).c_str());
            float bx = p.x + w;
            float b1 = BtnW("Copy invite link", 150 * S);
            bx -= b1; ImGui::SetCursorScreenPos(ImVec2(bx, p.y + 16 * S));
            if (Button("Copy invite link", ImVec2(b1, 40 * S), Btn::Ghost)) { ImGui::SetClipboardText(games::InviteLink(cl.placeId, cl.jobId).c_str()); Toast("Invite link copied. Friends who open it join this server."); }
            const std::string key = "now:" + std::to_string(cl.pid);
            const char* pl = g_profileOpen == key ? "Done" : "Profile";
            float b2 = BtnW(pl, 90 * S);
            bx -= b2 + 8 * S; ImGui::SetCursorScreenPos(ImVec2(bx, p.y + 16 * S));
            if (Button(pl, ImVec2(b2, 40 * S), Btn::Ghost)) g_profileOpen = g_profileOpen == key ? std::string() : key;
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 84 * S));
            ImGui::Dummy(ImVec2(0, 0));
            if (g_profileOpen == key) { ProfileEditor(c, cl.universeId, gi.name); ImGui::Dummy(ImVec2(0, 6 * S)); }
            ImGui::PopID();
        }
        EndCard();
    }

    // ---- this week
    {
        games::Week wk = games::ThisWeek();
        BeginCard("week", "THIS WEEK");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        TextAtRaw(dl, F.title, F.title->LegacySize, p, C_TEXT, wk.seconds ? Dur(wk.seconds).c_str() : "0m");
        std::string top;
        if (wk.topUniverse) {
            std::string tn;
            for (auto& g : hist) if (g.universeId == wk.topUniverse) tn = g.name;
            if (tn.empty()) tn = games::GameInfo(wk.topUniverse).name;
            if (!tn.empty()) top = Fmt1("Most played: %s", tn) + "  ·  " + Dur(wk.topSeconds);
        }
        TextAtRaw(dl, F.body, F.body->LegacySize, ImVec2(p.x, p.y + 40 * S), C_DIM, top.empty() ? T("Play something and it shows up here.") : top.c_str());
        // 7 bars, today on the right
        float cw = 300 * S, ch = 64 * S, bx0 = p.x + w - cw;
        int64_t mx = 1; for (auto v : wk.perDay) mx = std::max(mx, v);
        const char* days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        time_t now = time(nullptr); tm lt{}; localtime_s(&lt, &now);
        for (int i = 0; i < 7; ++i) {
            float bw = cw / 7 - 10 * S, x = bx0 + i * (cw / 7);
            float fh = std::max(3 * S, ch * (float)wk.perDay[i] / mx);
            float t = EaseOut((Since(g_pageT0) - 0.1f - i * 0.03f) / 0.4f);
            fh *= t;
            dl->AddRectFilled(ImVec2(x, p.y + ch - fh), ImVec2(x + bw, p.y + ch), A(i == 6 ? C_WHITE : IM_COL32(255, 255, 255, 70)), 4 * S);
            const char* d = T(days[(lt.tm_wday + 1 + i) % 7]);
            ImVec2 ds = MeasureRaw(F.tiny, F.tiny->LegacySize * 0.85f, d);
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize * 0.85f, ImVec2(x + (bw - ds.x) / 2, p.y + ch + 4 * S), i == 6 ? C_TEXT : C_FAINT, d);
        }
        ImGui::Dummy(ImVec2(w, ch + 22 * S));
        EndCard();
    }

    // ---- favorites + recent
    std::vector<games::Played> favs, recent;
    for (auto& g : hist) (g.favorite ? favs : recent).push_back(g);
    std::set<uint64_t> liveSet; for (auto& cl : inGame) liveSet.insert(cl.universeId);
    if (!favs.empty()) {
        BeginCard("favs", "FAVORITES");
        float w = ImGui::GetContentRegionAvail().x;
        for (auto& g : favs) GameRow(c, g, w, liveSet.count(g.universeId) > 0);
        EndCard();
    }
    BeginCard("recent", "RECENTLY PLAYED");
    if (recent.empty() && favs.empty()) {
        Wrapped(C_DIM, c.games.history ? "Nothing yet. Games you join (through Noirstrap or not) are listed here with your playtime, a Play button and a one-click rejoin."
                                        : "Game history is off (below).");
    } else if (recent.empty()) Text(F.body, C_DIM, "Everything you've played is in your favorites.");
    float w = ImGui::GetContentRegionAvail().x;
    int shown = 0;
    for (auto& g : recent) { if (++shown > 25) break; GameRow(c, g, w, liveSet.count(g.universeId) > 0); }
    EndCard();

    BeginCard("joinopts", "WHEN YOU JOIN A SERVER");
    ToggleRow("Crash card", "If Roblox crashes in a game, a card offers to rejoin.", &c.games.crashCard);
    ToggleRow("Rejoin key (Alt + R)", "Press Alt + R in Roblox to rejoin the server you are on. The client you are in closes and comes straight back. From Noirstrap, it opens the last server you played.", &c.games.rejoinKey);
    ToggleRow("Server card", "A small card over the game when you join: the game, where the server is (city and country) and a link friends can use to join you.", &c.games.serverCard);
    ToggleRow("Auto-reconnect", "If you lose connection (error 277, a server crash...), Noirstrap closes the stuck client and rejoins after a 5 second countdown you can cancel. Kicks, bans and \"joined from another device\" are never retried.", &c.games.autoReconnect);
    if (c.games.autoReconnect) {
        ToggleRow("Try the same server first", "Rejoins the exact server you were on if it's still up, otherwise any server of that game.", &c.games.sameServer);
        Text(F.tiny, C_FAINT, "The new client signs in with the account the Roblox app is logged in to.");
        ImGui::Dummy(ImVec2(0, 2 * S));
    }
    ToggleRow("Keep a game history", "Saves the games you play and for how long, on this PC only (history.json in Noirstrap's data folder).", &c.games.history);
    if (Button("Clear history", ImVec2(0, 40 * S), Btn::Ghost)) { games::ClearHistory(); Toast("History cleared (favorites kept)"); }
    EndCard();
}

// Home: the last few games, one click to play again.
static void JumpBackIn() {
    auto hist = games::History();
    if (hist.empty()) return;
    std::sort(hist.begin(), hist.end(), [](auto& a, auto& b) { return a.favorite != b.favorite ? a.favorite : a.lastPlayed > b.lastPlayed; });
    BeginCard("jump", "JUMP BACK IN");
    float w = ImGui::GetContentRegionAvail().x;
    int n = std::min<int>(4, (int)hist.size());
    float gap = 10 * S, tw = (w - gap * 3) / 4, th = 70 * S;
    for (int i = 0; i < n; ++i) {
        auto& g = hist[i];
        if (i) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 a = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("g", ImVec2(tw, th));
        bool hov = ImGui::IsItemHovered();
        float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
        if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s", T("Play")); }
        dl->AddRectFilled(a, ImVec2(a.x + tw, a.y + th), A(IM_COL32(255, 255, 255, (int)(10 + 16 * hv))), 12 * S);
        IconTile(dl, ImVec2(a.x + 9 * S, a.y + 9 * S), 52 * S, IconTex(g.icon), g.name);
        float tx = a.x + 70 * S, tmax = tw - 78 * S;
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(tx, a.y + 13 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, g.name.empty() ? "?" : g.name, tmax).c_str());
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(tx, a.y + 38 * S), C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, Ago(g.lastPlayed), tmax).c_str());
        if (hv > 0.01f) {   // play glyph fades in on hover
            ImVec2 cc(a.x + 35 * S, a.y + 35 * S);
            dl->AddCircleFilled(cc, 16 * S, A(IM_COL32(0, 0, 0, (int)(170 * hv))), 24);
            dl->AddTriangleFilled(ImVec2(cc.x - 5 * S, cc.y - 7 * S), ImVec2(cc.x - 5 * S, cc.y + 7 * S), ImVec2(cc.x + 8 * S, cc.y), A(IM_COL32(255, 255, 255, (int)(255 * hv))));
        }
        if (clicked && !LaunchBlocked()) { launcher::Queue(games::PlayUri(g.placeId)); Toast(Fmt1("Launching %s", g.name)); }
        ImGui::PopID();
    }
    EndCard();
}

// ------------------------------------------------------------------ Instances (manager)
static std::map<DWORD, std::pair<double, float>> g_volCache;   // pid -> (checked at, volume)

static void PageInstances(Config& c, const sysmon::Snapshot& s) {
    PageHeader("Instances", "Every running Roblox client: label them, see what each one is playing, set their volume and keep the background ones light.");

    BeginCard("mi");
    bool mi = c.multiInstance;
    if (ToggleRow("Multi-instance", "Noirstrap holds Roblox's single-instance lock so each new client stays open instead of closing the old one.", &mi))
        app::SetMultiInstance(mi);
    if (c.multiInstance && app::g_multiConflict) {
        Wrapped(C_TEXT, "A Roblox client was already running when this was turned on, so it owns the lock. Close every Roblox window once, then launch again.");
        ImGui::Dummy(ImVec2(0, 4 * S));
    }
    ToggleRow("Number windows", "Renames each window to \"Roblox #1\", \"Roblox #2\"... plus your label, so you can tell your accounts apart in Alt+Tab.", &c.renameWindows);
    ToggleRow("Throttle background clients", "With two or more running, the ones you aren't looking at drop to below-normal priority and get their RAM trimmed every 30 s.", &c.backgroundThrottle);
    ToggleRow("Efficiency mode for background clients", "Windows' efficiency mode (the leaf in Task Manager) for every client you're not in: less CPU, less heat, lower FPS while it's in the background. Full speed again as soon as you click into it.", &c.games.ecoBackground);
    ImGui::Dummy(ImVec2(0, 2 * S));
    bool blocked = LaunchBlocked();
    if (Button(blocked ? "Working..." : "Launch new instance", ImVec2(0, 0), Btn::Primary, !blocked)) launcher::Queue("");
    if (s.roblox.size() >= 1) {   // lay the windows out
        ImGui::SameLine(0, 18 * S);
        float y = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(y + 12 * S);
        Text(F.tiny, C_DIM, "ARRANGE");
        ImGui::SameLine(0, 10 * S);
        ImGui::SetCursorPosY(y + 3 * S);
        const char* lay[] = { "Grid", "Side by side", "Main + side" };
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine(0, 6 * S);
            ImGui::SetCursorPosY(y + 3 * S);
            if (Button(lay[i], ImVec2(0, 40 * S), Btn::Ghost)) Toast(sysmon::Arrange(i) ? "Windows arranged" : "No Roblox windows to arrange");
        }
    }
    EndCard();

    if (s.roblox.empty()) {
        BeginCard("none", "RUNNING");
        Text(F.body, C_DIM, "No Roblox clients running.");
        EndCard();
    }
    double now = ImGui::GetTime();
    for (auto& r : s.roblox) {
        ImGui::PushID((int)r.pid);
        char id[32]; snprintf(id, sizeof id, "cl%lu", r.pid);
        BeginCard(id);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        // big number + label
        char num[8]; snprintf(num, 8, "%d", r.index);
        TextAtRaw(dl, F.title, F.title->LegacySize, ImVec2(p.x, p.y - 2 * S), C_TEXT, num);
        std::string& label = c.games.labels[std::to_string(r.index)];
        ImGui::SetCursorScreenPos(ImVec2(p.x + 44 * S, p.y));
        ImGui::SetNextItemWidth(220 * S);
        if (ImGui::InputTextWithHint("##label", T("Label (Main, Alt...)"), &label)) { if (label.size() > 20) label.resize(20); Dirty(); }
        games::Client gc;
        std::string playing = T("In the menus");
        if (games::ClientFor(r.pid, gc) && gc.inGame) {
            games::Info gi = games::GameInfo(gc.universeId);
            playing = gi.name.empty() ? T("In a game") : gi.name;
            games::Server sv = games::ServerInfo(gc.serverIp);
            if (sv.done && !sv.city.empty()) playing += "  ·  " + sv.city + (sv.country.empty() ? "" : ", " + sv.country);
        }
        char stats[160];
        snprintf(stats, sizeof stats, "%.0f MB  ·  CPU %.0f%%  ·  GPU %.0f%%  ·  pid %lu%s%s%s", r.ramMB, r.cpuPct, r.gpuPct, r.pid,
                 r.focused ? T("  ·  focused") : "", r.throttled ? T("  ·  throttled") : "", r.eco ? T("  ·  efficiency mode") : "");
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(p.x + 276 * S, p.y + 2 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, playing, w - 276 * S).c_str());
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + 276 * S, p.y + 24 * S), C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, stats, w - 276 * S).c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 52 * S));

        // volume on one row, actions on the next (everything fits the card at any width / language)
        auto& vc = g_volCache[r.pid];
        if (now - vc.first > 0.6) { vc.first = now; vc.second = sysmon::GetVolume(r.pid); }
        float vol = vc.second < 0 ? 1.f : vc.second;
        ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "Volume"); ImGui::SameLine(100 * S);
        ImGui::PushID("vol");
        ImGui::SetNextItemWidth(std::min(320 * S, w - 100 * S - BtnW("Unmute", 96 * S) - 12 * S));
        int vi = (int)std::lround(vol * 100);
        if (SliderCore(true, &vi, 0, 100, vi == 0 ? "Muted" : "%d%%")) { sysmon::SetVolume(r.pid, vi / 100.f); vc.second = vi / 100.f; }
        ImGui::PopID();
        ImGui::SameLine(0, 10 * S);
        const char* ml = vol <= 0.001f ? "Unmute" : "Mute";
        if (Button(ml, ImVec2(BtnW("Unmute", 96 * S), 38 * S), Btn::Ghost)) { float nv = vol <= 0.001f ? 1.f : 0.f; sysmon::SetVolume(r.pid, nv); vc.second = nv; }

        ImGui::AlignTextToFramePadding(); Text(F.semi, C_TEXT, "Priority"); ImGui::SameLine(100 * S);
        ImGui::SetNextItemWidth(170 * S);
        if (ImGui::BeginCombo("##prio", PrioName(r.priority))) {
            const DWORD opts[] = { BELOW_NORMAL_PRIORITY_CLASS, NORMAL_PRIORITY_CLASS, ABOVE_NORMAL_PRIORITY_CLASS, HIGH_PRIORITY_CLASS };
            for (DWORD o : opts)
                if (ImGui::Selectable(PrioName(o), o == r.priority))
                    if (!sysmon::SetPriority(r.pid, o)) Toast("Windows refused the priority change for that client");
            ImGui::EndCombo();
        }
        ImGui::SameLine(0, 10 * S);
        if (Button("Focus", ImVec2(0, 38 * S), Btn::Ghost)) sysmon::Focus(r.hwnd);
        ImGui::SameLine(0, 6 * S);
        if (Button("Trim RAM", ImVec2(0, 38 * S), Btn::Ghost)) Toast(sysmon::TrimMemory(r.pid) ? "Trimmed working set" : "Couldn't trim that client");
        ImGui::SameLine(0, 6 * S);
        if (Button("Close", ImVec2(0, 38 * S), Btn::Ghost)) sysmon::Kill(r.pid);
        if (vc.second < 0) Text(F.tiny, C_FAINT, "Volume appears once this client plays a sound.");
        EndCard();
        ImGui::PopID();
    }

    BeginCard("alt", "PLAYING ON AN ALT ACCOUNT");
    Wrapped(C_DIM, "Noirstrap never asks for your login. Each client signs in with the account of whichever browser launched it:");
    ImGui::Dummy(ImVec2(0, 4 * S));
    const char* steps[] = {
        "Make Noirstrap the default launcher (Home or Settings).",
        "Join a game on roblox.com with your main account. Client #1 opens.",
        "Open a second browser profile or a private window, log in to your alt, and join. Client #2 opens on the alt and #1 keeps running.",
        "Repeat for more accounts. Use Focus above, or Alt+Tab, to switch between them.",
    };
    for (int i = 0; i < 4; ++i) {
        Text(F.semi, C_TEXT, "%d", i + 1); ImGui::SameLine(0, 14 * S);
        Wrapped(C_TEXT, steps[i]);
    }
    EndCard();
}

// ------------------------------------------------------------------ crosshair (Overlay page)
static ImU32 XCol(uint32_t argb, int alpha) { return IM_COL32((argb >> 16) & 255, (argb >> 8) & 255, argb & 255, alpha); }

static void DrawCrosshair(ImDrawList* dl, ImVec2 c0, const CrosshairCfg& c, float k) {
    auto prims = crosshair::Shape(c);
    int a = std::clamp(c.opacity * 255 / 100, 10, 255);
    float T0 = std::max(1.f, c.thickness) * k;
    for (int pass = c.outline ? 0 : 1; pass < 2; ++pass) {
        ImU32 col = pass == 0 ? IM_COL32(0, 0, 0, (int)(a * 0.85f)) : XCol(c.color, a);
        float th = T0 + (pass == 0 ? 2.f * k : 0.f);
        for (auto& p : prims) {
            if (p.kind == crosshair::Prim::Line) {
                ImVec2 d(p.x2 - p.x1, p.y2 - p.y1); float L = std::sqrt(d.x * d.x + d.y * d.y); if (L < 0.01f) continue;
                d.x /= L; d.y /= L;
                float ext = th * 0.5f;   // square caps like the real one
                dl->AddLine(ImVec2(c0.x + p.x1 * k - d.x * ext, c0.y + p.y1 * k - d.y * ext), ImVec2(c0.x + p.x2 * k + d.x * ext, c0.y + p.y2 * k + d.y * ext), col, th);
            } else if (p.kind == crosshair::Prim::Ring) dl->AddCircle(c0, p.r * k, col, 48, th);
            else dl->AddCircleFilled(c0, p.r * k + (pass == 0 ? k : 0), col, 24);
        }
    }
}

static void CrosshairCard(Config& c) {
    BeginCard("xhair", "CROSSHAIR");
    CrosshairCfg& x = c.crosshair;
    ToggleRow("Crosshair", "A crosshair in the middle of the Roblox window. It's drawn by Noirstrap on top of the game, so it works in every game and clicks go straight through.", &x.enabled);
    ImGui::Dummy(ImVec2(0, 2 * S));
    float w = ImGui::GetContentRegionAvail().x;
    // preview over a game-like scene, at 2x
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float pw = 220 * S, ph = 160 * S;
    DarkScene(dl, p, ImVec2(p.x + pw, p.y + ph), nullptr, 12 * S);
    DrawCrosshair(dl, ImVec2(p.x + pw / 2, p.y + ph / 2), x, 2.f * S);
    TextAt(dl, F.tiny, F.tiny->LegacySize * 0.85f, ImVec2(p.x + 10 * S, p.y + ph - 20 * S), C_DIM, "Preview (2x)");
    // styles
    ImGui::SetCursorScreenPos(ImVec2(p.x + pw + 20 * S, p.y));
    ImGui::BeginGroup();
    Text(F.semi, C_TEXT, "Style");
    float tile = 52 * S;
    for (int i = 0; i < crosshair::kStyles; ++i) {
        if (i) ImGui::SameLine(0, 8 * S);
        ImGui::PushID(i);
        ImVec2 a = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("st", ImVec2(tile, tile))) { x.style = i; Dirty(); }
        bool hov = ImGui::IsItemHovered();
        if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s", T(crosshair::StyleName(i))); }
        float sel = Approach(ImGui::GetItemID(), x.style == i ? 1.f : 0.f, 14.f);
        dl->AddRectFilled(a, ImVec2(a.x + tile, a.y + tile), A(Mix(IM_COL32(255, 255, 255, hov ? 22 : 10), IM_COL32(255, 255, 255, 40), sel)), 10 * S);
        dl->AddRect(a, ImVec2(a.x + tile, a.y + tile), A(Mix(IM_COL32(255, 255, 255, 30), C_WHITE, sel)), 10 * S, 0, (1 + sel) * S);
        CrosshairCfg demo = x; demo.style = i; demo.size = 7; demo.gap = 3; demo.thickness = 2; demo.color = 0xFFFFFFFF; demo.opacity = 100; demo.centerDot = false;
        DrawCrosshair(dl, ImVec2(a.x + tile / 2, a.y + tile / 2), demo, 1.1f * S);
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    Text(F.semi, C_TEXT, "Colour");
    const uint32_t cols[] = { 0xFFFFFFFF, 0xFF000000, 0xFFFF3B3B, 0xFF39FF6A, 0xFF35E0FF, 0xFFFFE135, 0xFFFF5FD2, 0xFFB388FF };
    for (int i = 0; i < 8; ++i) {
        if (i) ImGui::SameLine(0, 8 * S);
        ImGui::PushID(100 + i);
        ImVec2 a = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("col", ImVec2(30 * S, 30 * S))) { x.color = cols[i]; Dirty(); }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        bool on = (x.color & 0xFFFFFF) == (cols[i] & 0xFFFFFF);
        ImVec2 cc(a.x + 15 * S, a.y + 15 * S);
        if (on) dl->AddCircle(cc, 14 * S, A(C_WHITE), 24, 2 * S);
        dl->AddCircleFilled(cc, 10 * S, A(XCol(cols[i], 255)), 24);
        dl->AddCircle(cc, 10 * S, A(IM_COL32(255, 255, 255, 60)), 24, 1 * S);
        ImGui::PopID();
    }
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(ImVec2(p.x, std::max(p.y + ph, ImGui::GetItemRectMax().y) + 12 * S));
    ImGui::Dummy(ImVec2(0, 0));
    SliderRow("Size", &x.size, 2.f, 30.f, "%.0f px", 130);
    SliderRow("Thickness", &x.thickness, 1.f, 8.f, "%.0f px", 130);
    SliderRow("Gap", &x.gap, 0.f, 20.f, "%.0f px", 130);
    SliderRowInt("Opacity", &x.opacity, 10, 100, "%d%%", 130);
    ToggleRow("Black outline", "Keeps it visible on bright and dark backgrounds.", &x.outline);
    ToggleRow("Centre dot", nullptr, &x.centerDot);
    Text(F.semi, C_TEXT, "Show / hide in game");
    { const char* l[] = { "Alt + H", "Alt + K", "Ctrl + Shift + H" }; const int v[] = { 0, 1, 2 }; Segmented("xkey", &x.key, l, v, 3); }
    Text(F.tiny, C_FAINT, "Games can have their own crosshair setting (Games > Profile).");
    (void)w;
    EndCard();
}

// ------------------------------------------------------------------ stopwatch / timer (Overlay page)
static void SpeedrunCard(Config& c) {
    BeginCard("speedrun", "TIMER");
    SpeedrunCfg& x = c.speedrun;
    char desc[256];
    snprintf(desc, sizeof desc, T("A stopwatch to the millisecond or a countdown, in the top-left of the Roblox window. %s shows or hides it in game, and you can click its title to switch between the two."), speedrun::ShowKeyName(x.key));
    ToggleRow("Timer overlay", desc, &x.enabled);
    ImGui::Dummy(ImVec2(0, 2 * S));
    {
        const char* l[] = { "Stopwatch", "Countdown" }; const int v[] = { 0, 1 };
        if (Segmented("srmode", &x.mode, l, v, 2)) speedrun::Reset();
    }
    if (x.mode == 1) {
        Text(F.semi, C_TEXT, "Length");
        const char* l[] = { "5 min", "10 min", "15 min", "30 min", "40 min", "60 min" }; const int v[] = { 5, 10, 15, 30, 40, 60 };
        int before = x.minutes;
        Segmented("srlen", &x.minutes, l, v, 6);
        SliderRowInt("Custom", &x.minutes, 1, 180, "%d min", 130, 320);
        if (x.minutes != before && !speedrun::Running()) speedrun::Reset();
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    // live preview: the same clock the overlay shows
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float pw = 290 * S, ph = 128 * S;
    DarkScene(dl, p, ImVec2(p.x + pw, p.y + ph), nullptr, 12 * S);
    double sec = speedrun::Seconds();
    bool run = speedrun::Running(), started = run || sec > 0, done = x.mode == 1 && speedrun::Done(), cd = x.mode == 1;
    ImVec2 b0(p.x + 14 * S, p.y + 14 * S), b1(p.x + pw - 14 * S, p.y + ph - 14 * S);
    dl->AddRectFilled(b0, b1, A(IM_COL32(6, 6, 6, 220)), 12 * S);
    dl->AddRect(b0, b1, A(IM_COL32(255, 255, 255, run || done ? 110 : 60)), 12 * S, 0, 1 * S);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize * 0.8f, ImVec2(b0.x + 14 * S, b0.y + 12 * S), C_DIM, cd ? "T I M E R" : "S T O P W A T C H");
    const char* st = T(done ? "TIME'S UP" : run ? "LIVE" : started ? "PAUSED" : "READY");
    ImVec2 sts = MeasureRaw(F.tiny, F.tiny->LegacySize * 0.8f, st);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize * 0.8f, ImVec2(b1.x - 14 * S - sts.x, b0.y + 12 * S), run || done ? C_WHITE : C_DIM, st);
    if (run) dl->AddCircleFilled(ImVec2(b1.x - 22 * S - sts.x, b0.y + 12 * S + sts.y * 0.5f), 3 * S,
                                 A(IM_COL32(255, 255, 255, (int)(140 + 115 * (0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 5.2f))))), 12);
    std::string big, msTxt;
    speedrun::Display(x, sec, big, msTxt);
    float bs = F.hero->LegacySize * 0.8f, ss = bs * 0.6f;
    ImVec2 bsz = MeasureRaw(F.hero, bs, big.c_str());
    ImU32 dc = started || cd ? C_WHITE : C_DIM;
    TextAtRaw(dl, F.hero, bs, ImVec2(b0.x + 14 * S, b0.y + 32 * S), dc, big.c_str());
    if (!msTxt.empty())
        TextAtRaw(dl, F.hero, ss, ImVec2(b0.x + 16 * S + bsz.x, b0.y + 32 * S + bsz.y - MeasureRaw(F.hero, ss, msTxt.c_str()).y - 2 * S), run ? C_WHITE : C_DIM, msTxt.c_str());
    // controls, right of the preview
    ImGui::SetCursorScreenPos(ImVec2(p.x + pw + 20 * S, p.y + 14 * S));
    ImGui::BeginGroup();
    if (Button(run ? "Pause" : started ? "Resume" : "Start", ImVec2(120 * S, 40 * S), Btn::Primary)) speedrun::StartPause();   // buttons can still resume
    ImGui::SameLine(0, 8 * S);
    if (Button(done ? "Stop alarm" : "Reset", ImVec2(100 * S, 40 * S), done ? Btn::Primary : Btn::Ghost, started)) speedrun::Reset();
    ImGui::Dummy(ImVec2(0, 2 * S));
    if (Button(speedrun::Shown() ? "Hide in game" : "Show in game", ImVec2(228 * S, 36 * S), Btn::Subtle)) speedrun::ToggleShown();
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(ImVec2(p.x, std::max(p.y + ph, ImGui::GetItemRectMax().y) + 12 * S));
    ImGui::Dummy(ImVec2(0, 0));
    Text(F.semi, C_TEXT, "Show / hide in game");
    { const char* l[] = { "Alt + T", "Alt + Y", "Ctrl + Shift + T" }; const int v[] = { 0, 1, 2 }; Segmented("srkey", &x.key, l, v, 3); }
    ImGui::Dummy(ImVec2(0, 4 * S));
    Text(F.semi, C_TEXT, "Timer key");
    { const char* l[] = { "F1", "F4", "F5", "Home", "Alt + S" }; const int v[] = { 0, 1, 2, 3, 4 }; Segmented("srrun", &x.runKey, l, v, 5); }
    Text(F.tiny, C_FAINT, "Press once to start, again to pause, again to reset. Only works while you're in Roblox or Noirstrap.");
    ImGui::Dummy(ImVec2(0, 4 * S));
    SliderRow("Size", &x.scale, 0.7f, 1.8f, "%.1fx", 130);
    SliderRowInt("Opacity", &x.opacity, 20, 100, "%d%%", 130, 320);
    ToggleRow("Key reminder", "Shows the start and reset keys under the time while it isn't running.", &x.hints);
    if (x.mode == 1) {
        ToggleRow("Alarm when time's up", "A loud beeping that keeps going until you stop it. The timer always comes back on screen at 0:00 and flashes, with a frame around Roblox.", &x.sound);
    }
    EndCard();
}

// ------------------------------------------------------------------ Replay
// ------------------------------------------------------------------ clip editor (Replay page)
static double g_trimIn = 0, g_trimOut = -1;

static std::string ClipTime(double s) {
    s = std::max(0.0, s);
    char b[32]; snprintf(b, sizeof b, "%d:%04.1f", (int)(s / 60), std::fmod(s, 60.0));
    return b;
}

static void ClipEditorView() {
    fs::path path = clipedit::Path();
    // header: back + the clip's name
    if (Button("Back to clips", ImVec2(0, 38 * S), Btn::Ghost)) { clipedit::Close(); clipedit::ClearExport(); return; }
    ImGui::SameLine(0, 14 * S);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8 * S);
    Text(F.semi, C_TEXT, "%s", util::Narrow(path.stem().wstring()).c_str());
    ImGui::Dummy(ImVec2(0, 6 * S));

    std::string err = clipedit::Error();
    if (!err.empty()) {
        BeginCard("ce-err");
        Text(F.semi, C_TEXT, "%s", T(err.c_str()));
        Text(F.body, C_DIM, "You can still open it in your own video player.");
        if (Button("Open in video player", ImVec2(0, 40 * S), Btn::Ghost)) ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        EndCard();
        return;
    }

    double dur = clipedit::Duration(), now = clipedit::Time();
    if (dur > 0 && g_trimOut < 0) { g_trimIn = 0; g_trimOut = dur; }
    double in = g_trimIn, out = g_trimOut > 0 ? g_trimOut : dur;
    bool playing = clipedit::Playing();
    // plays the selection on a loop
    if (playing && dur > 0 && (now >= out - 0.02 || now < in - 0.25)) { clipedit::Seek(in); now = in; }

    BeginCard("ce");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x;
    int vw = 0, vh = 0;
    ID3D11ShaderResourceView* srv = clipedit::Frame(vw, vh);
    float boxH = std::min(w * 9.f / 16.f, 430 * S);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 q(p.x + w, p.y + boxH);
    dl->AddRectFilled(p, q, A(IM_COL32(0, 0, 0, 255)), 12 * S);
    if (srv && vw > 0 && vh > 0) {
        float k = std::min(w / vw, boxH / vh);
        float iw = vw * k, ih = vh * k;
        ImVec2 i0(p.x + (w - iw) / 2, p.y + (boxH - ih) / 2);
        dl->AddImageRounded((ImTextureID)(intptr_t)srv, i0, ImVec2(i0.x + iw, i0.y + ih), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 10 * S);
    } else {
        const char* l = T(dur > 0 ? "" : "Loading...");
        ImVec2 ls = MeasureRaw(F.body, F.body->LegacySize, l);
        TextAtRaw(dl, F.body, F.body->LegacySize, ImVec2(p.x + (w - ls.x) / 2, p.y + (boxH - ls.y) / 2), C_DIM, l);
    }
    ImGui::InvisibleButton("##video", ImVec2(w, boxH));
    bool vHov = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked()) { if (playing) clipedit::Pause(); else { if (now < in || now >= out - 0.05) clipedit::Seek(in); clipedit::Play(); } }
    if (!playing && dur > 0) {   // big play glyph while paused
        ImVec2 cc(p.x + w / 2, p.y + boxH / 2);
        float r = 30 * S;
        dl->AddCircleFilled(cc, r, A(IM_COL32(0, 0, 0, vHov ? 170 : 130)), 40);
        dl->AddTriangleFilled(ImVec2(cc.x - 9 * S, cc.y - 13 * S), ImVec2(cc.x - 9 * S, cc.y + 13 * S), ImVec2(cc.x + 14 * S, cc.y), A(C_WHITE));
    }
    if (vHov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // timeline: the kept part bright, handles at each end, the playhead in white
    ImGui::Dummy(ImVec2(0, 10 * S));
    ImVec2 t0 = ImGui::GetCursorScreenPos();
    float th = 46 * S, hw = 12 * S;
    float x0 = t0.x + hw, x1 = t0.x + w - hw;
    auto X = [&](double s) { return dur > 0 ? x0 + (float)(s / dur) * (x1 - x0) : x0; };
    auto Tm = [&](float x) { return dur > 0 ? std::clamp((double)(x - x0) / (x1 - x0) * dur, 0.0, dur) : 0.0; };
    dl->AddRectFilled(ImVec2(x0, t0.y + 8 * S), ImVec2(x1, t0.y + th - 8 * S), A(IM_COL32(255, 255, 255, 14)), 6 * S);
    float a = X(in), b = X(out);
    dl->AddRectFilled(ImVec2(a, t0.y + 8 * S), ImVec2(b, t0.y + th - 8 * S), A(IM_COL32(255, 255, 255, 40)), 6 * S);
    dl->AddRect(ImVec2(a, t0.y + 4 * S), ImVec2(b, t0.y + th - 4 * S), A(C_WHITE), 6 * S, 0, 2 * S);
    // the two handles first: where they overlap the track, the item added first gets the mouse
    static float grabDx = 0;
    auto handle = [&](const char* id, double& v, bool left) {
        float x = X(v);
        ImVec2 h0(left ? x - hw : x, t0.y), h1(left ? x : x + hw, t0.y + th);
        // the grab area is wider than the drawn handle, reaching a little into the clip
        float g0 = left ? x - hw - 4 * S : x - 8 * S, gw = hw + 12 * S;
        ImGui::SetCursorScreenPos(ImVec2(g0, t0.y));
        ImGui::InvisibleButton(id, ImVec2(gw, th));
        bool act = ImGui::IsItemActive(), hov = ImGui::IsItemHovered();
        if (ImGui::IsItemActivated()) grabDx = ImGui::GetIO().MousePos.x - x;   // no jump on grab
        if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (act && dur > 0) {
            double t = Tm(ImGui::GetIO().MousePos.x - grabDx);
            v = left ? std::min(t, g_trimOut - 0.5) : std::max(t, g_trimIn + 0.5);
            v = std::clamp(v, 0.0, dur);
            clipedit::Pause();
            clipedit::Seek(v);
        }
        dl->AddRectFilled(h0, h1, A(act || hov ? C_WHITE : IM_COL32(230, 230, 230, 255)), 4 * S, left ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersRight);
        float mx = (h0.x + h1.x) / 2;
        dl->AddLine(ImVec2(mx, t0.y + th * 0.35f), ImVec2(mx, t0.y + th * 0.65f), A(IM_COL32(0, 0, 0, 200)), 1.5f * S);
    };
    if (dur > 0) { handle("##in", g_trimIn, true); handle("##out", g_trimOut, false); }
    // then the track: click / drag anywhere else on it to scrub
    ImGui::SetCursorScreenPos(ImVec2(x0, t0.y));
    ImGui::InvisibleButton("##track", ImVec2(std::max(1.f, x1 - x0), th));
    if (ImGui::IsItemActive() && dur > 0) clipedit::Seek(Tm(ImGui::GetIO().MousePos.x));
    float px = X(now);
    dl->AddLine(ImVec2(px, t0.y), ImVec2(px, t0.y + th), A(C_WHITE), 2 * S);
    dl->AddCircleFilled(ImVec2(px, t0.y), 4 * S, A(C_WHITE), 12);
    ImGui::SetCursorScreenPos(ImVec2(t0.x, t0.y + th + 10 * S));

    // controls
    if (Button(playing ? "Pause" : "Play", ImVec2(100 * S, 40 * S), Btn::Primary, dur > 0)) {
        if (playing) clipedit::Pause();
        else { if (now < in || now >= out - 0.05) clipedit::Seek(in); clipedit::Play(); }
    }
    ImGui::SameLine(0, 8 * S);
    if (Button("Start here", ImVec2(0, 40 * S), Btn::Ghost, dur > 0 && now < g_trimOut - 0.5)) g_trimIn = now;
    ImGui::SameLine(0, 8 * S);
    if (Button("End here", ImVec2(0, 40 * S), Btn::Ghost, dur > 0 && now > g_trimIn + 0.5)) g_trimOut = now;
    ImGui::SameLine(0, 8 * S);
    if (Button("Keep all", ImVec2(0, 40 * S), Btn::Subtle, dur > 0 && (g_trimIn > 0 || g_trimOut < dur))) { g_trimIn = 0; g_trimOut = dur; }
    ImGui::SameLine(0, 8 * S);
    if (Button(clipedit::Muted() ? "Sound off" : "Sound on", ImVec2(0, 40 * S), Btn::Subtle, dur > 0)) clipedit::SetMuted(!clipedit::Muted());
    ImGui::SameLine(0, 14 * S);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 10 * S);
    {
        std::string info = ClipTime(now) + " / " + ClipTime(dur) + "    " + T("Keeping") + " " + ClipTime(out - in);
        Text(F.body, C_DIM, "%s", info.c_str());
    }
    EndCard();

    // save
    BeginCard("ce-save", "SAVE");
    clipedit::ExportState ex = clipedit::GetExport();
    if (ex.busy) {
        Text(F.semi, C_TEXT, "Saving...");
        ImVec2 bp = ImGui::GetCursorScreenPos();
        float bw = ImGui::GetContentRegionAvail().x;
        dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + 6 * S), A(IM_COL32(255, 255, 255, 20)), 3 * S);
        dl->AddRectFilled(bp, ImVec2(bp.x + bw * std::clamp(ex.progress, 0.02f, 1.f), bp.y + 6 * S), A(C_WHITE), 3 * S);
        ImGui::Dummy(ImVec2(bw, 10 * S));
    } else {
        Text(F.body, C_DIM, "Saves the part you kept as a new clip. The original stays as it is.");
        ImGui::Dummy(ImVec2(0, 2 * S));
        if (Button("Save clip", ImVec2(0, 42 * S), Btn::Primary, dur > 0)) { clipedit::Pause(); clipedit::Export(in, out, false); }
        ImGui::SameLine(0, 8 * S);
        if (Button("Save for Discord", ImVec2(0, 42 * S), Btn::Ghost, dur > 0)) { clipedit::Pause(); clipedit::Export(in, out, true); }
        Text(F.tiny, C_FAINT, "For Discord: made small enough to send without Nitro (under 10 MB). Long clips get a smaller picture.");
        if (!ex.error.empty()) Text(F.body, C_TEXT, "%s", T(ex.error.c_str()));
        if (!ex.out.empty()) {
            ImGui::Dummy(ImVec2(0, 4 * S));
            std::error_code ec;
            std::string done = std::string(T("Saved")) + ": " + util::Narrow(ex.out.filename().wstring()) + "  ·  " + util::FormatBytes(fs::file_size(ex.out, ec));
            Text(F.semi, C_TEXT, "%s", done.c_str());
            if (Button("Copy to paste in Discord", ImVec2(0, 40 * S), Btn::Primary)) {
                if (clipedit::CopyToClipboard(ex.out)) Toast("Copied. Press Ctrl + V in Discord to send it.");
                else Toast("Couldn't copy it");
            }
            ImGui::SameLine(0, 8 * S);
            if (Button("Show in folder", ImVec2(0, 40 * S), Btn::Ghost)) {
                std::wstring arg = L"/select,\"" + ex.out.wstring() + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
            }
            ImGui::SameLine(0, 8 * S);
            if (Button("Edit the new clip", ImVec2(0, 40 * S), Btn::Ghost)) { fs::path np = ex.out; clipedit::ClearExport(); g_trimOut = -1; clipedit::Open(np); }
        }
    }
    EndCard();
}

static void PageReplay(Config& c) {
    if (clipedit::IsOpen()) {
        PageHeader("Edit clip", "Drag the white handles to keep only the part you want, then save it.");
        ClipEditorView();
        return;
    }
    PageHeader("Replay", "Instant replay: Noirstrap keeps the last moments of your game in memory and saves them as a video when you press the key.");
    ReplayCfg& r = c.replay;

    BeginCard("rp");
    ToggleRow("Instant replay", "Records the Roblox window you're playing in (only that window, never the rest of your screen) into a rolling buffer in memory, using your graphics card's video encoder. Nothing is saved until you press the key.", &r.enabled);
    replay::State st = replay::GetState();
    StatusDot(st == replay::State::Recording, st == replay::State::Recording);
    std::string desc = replay::Describe();
    if (st == replay::State::Recording) {
        char b[64]; snprintf(b, sizeof b, T("  ·  %.0f s buffered"), replay::Buffered());
        desc = T(desc) + std::string(b);
    } else desc = T(desc);
    Text(F.body, st == replay::State::Error ? C_TEXT : st == replay::State::Recording ? C_TEXT : C_DIM, "%s", desc.c_str());
    std::string enc = replay::Encoder();
    if (!enc.empty()) Text(F.tiny, C_FAINT, "%s", (std::string(T("Encoder: ")) + enc).c_str());
    ImGui::Dummy(ImVec2(0, 4 * S));
    Text(F.semi, C_TEXT, "Save the clip");
    { const char* l[] = { "Alt + C", "Alt + V", "Ctrl + Shift + R" }; const int v[] = { 0, 1, 2 }; Segmented("rkey", &r.key, l, v, 3); }
    Text(F.tiny, C_FAINT, "Works while Roblox is in front. If another app (like the NVIDIA overlay) already uses it, pick another.");
    EndCard();

    BeginCard("rpq", "CLIP");
    Text(F.semi, C_TEXT, "Length");
    { const char* l[] = { "15 s", "30 s", "1 min", "2 min" }; const int v[] = { 15, 30, 60, 120 }; Segmented("rlen", &r.seconds, l, v, 4); }
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(F.semi, C_TEXT, "Quality");
    { const char* l[] = { "720p", "1080p", "Window size" }; const int v[] = { 0, 1, 2 }; Segmented("rq", &r.quality, l, v, 3); }
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(F.semi, C_TEXT, "Frame rate");
    { const char* l[] = { "30 FPS", "60 FPS" }; const int v[] = { 30, 60 }; Segmented("rfps", &r.fps, l, v, 2); }
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(F.semi, C_TEXT, "Sound");
    { const char* l[] = { "None", "Roblox only", "Everything you hear" }; const int v[] = { 0, 1, 2 }; Segmented("raud", &r.audio, l, v, 3); }
    Text(F.tiny, C_FAINT, "\"Roblox only\" leaves out Discord calls, music and notifications.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    {
        double mb = (r.quality == 0 ? 8.0 : 15.0) * (r.fps == 30 ? 0.6 : 1.0) * r.seconds / 8.0;
        char b[128]; snprintf(b, sizeof b, T("About %.0f MB of memory while recording, and per clip."), mb);
        Text(F.tiny, C_DIM, "%s", b);
    }
    ToggleRow("Show a card when a clip is saved", nullptr, &r.showCard);
    EndCard();

    BeginCard("rpf", "YOUR CLIPS");
    fs::path folder = replay::Folder();
    Text(F.body, C_DIM, "%s", util::Narrow(folder.wstring()).c_str());
    if (Button("Open folder", ImVec2(0, 40 * S), Btn::Ghost)) { util::MakeDirs(folder); util::OpenInExplorer(folder); }
    ImGui::SameLine(0, 8 * S);
    if (Button("Change...", ImVec2(0, 40 * S), Btn::Ghost)) {
        std::wstring d;
        if (PickFile(L"Where should clips go?", {}, d, true)) { r.folder = util::Narrow(d); Dirty(); }
    }
    if (!r.folder.empty()) { ImGui::SameLine(0, 8 * S); if (Button("Use Videos folder", ImVec2(0, 40 * S), Btn::Ghost)) { r.folder.clear(); Dirty(); } }
    ImGui::Dummy(ImVec2(0, 6 * S));
    static std::vector<replay::Clip> clips;
    static double clipsAt = -10;
    if (ImGui::GetTime() - clipsAt > 2) { clips = replay::Clips(); clipsAt = ImGui::GetTime(); }
    if (clips.empty()) Text(F.body, C_FAINT, "No clips yet.");
    float w = ImGui::GetContentRegionAvail().x;
    for (size_t i = 0; i < clips.size() && i < 20; ++i) {
        auto& cl = clips[i];
        ImGui::PushID((int)i);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = 48 * S;
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(IM_COL32(255, 255, 255, 8)), 10 * S);
        // play glyph
        ImVec2 cc(p.x + 24 * S, p.y + h / 2);
        dl->AddTriangleFilled(ImVec2(cc.x - 5 * S, cc.y - 7 * S), ImVec2(cc.x - 5 * S, cc.y + 7 * S), ImVec2(cc.x + 8 * S, cc.y), A(C_TEXT));
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(p.x + 46 * S, p.y + 6 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, cl.name, w - 330 * S).c_str());
        std::string sub = util::FormatBytes(cl.bytes) + "  ·  " + Ago(cl.when);
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + 46 * S, p.y + 27 * S), C_DIM, sub.c_str());
        float bx = p.x + w - 8 * S;
        auto btn = [&](const char* l, float bw, Btn k) { bw = BtnW(l, bw); bx -= bw; ImGui::SetCursorScreenPos(ImVec2(bx, p.y + 6 * S)); bool rr = Button(l, ImVec2(bw, 36 * S), k); bx -= 6 * S; return rr; };
        if (btn("Delete", 76 * S, Btn::Ghost)) { RecycleFile(cl.path); clipsAt = -10; Toast("Moved to the Recycle Bin"); }
        if (btn("Show", 70 * S, Btn::Ghost)) { std::wstring a = L"/select,\"" + cl.path.wstring() + L"\""; ShellExecuteW(nullptr, L"open", L"explorer.exe", a.c_str(), nullptr, SW_SHOWNORMAL); }
        if (btn("Edit", 70 * S, Btn::Primary)) { g_trimOut = -1; clipedit::ClearExport(); clipedit::Open(cl.path); }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 6 * S));
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::PopID();
    }
    EndCard();
}

// ------------------------------------------------------------------ Mods
static std::map<std::string, std::pair<ID3D11ShaderResourceView*, ID3D11ShaderResourceView*>> g_curTex;   // id -> (arrow, pointer)
static std::map<std::string, ImFont*> g_fontPrev;
static std::vector<std::string> g_fontWant;
static int g_curGroup = 0, g_fontGroup = 0;

static void ClearCursorTex() {
    for (auto& [k, v] : g_curTex) { if (v.first) v.first->Release(); if (v.second) v.second->Release(); }
    g_curTex.clear();
}

static std::pair<ID3D11ShaderResourceView*, ID3D11ShaderResourceView*> CursorTex(const std::string& id) {
    auto it = g_curTex.find(id);
    if (it != g_curTex.end()) return it->second;
    std::vector<uint8_t> a, b;
    std::pair<ID3D11ShaderResourceView*, ID3D11ShaderResourceView*> t{ nullptr, nullptr };
    if (mods::CursorPixels(id, false, a)) t.first = MakeTex(64, 64, a.data());
    if (mods::CursorPixels(id, true, b)) t.second = MakeTex(64, 64, b.data());
    g_curTex[id] = t;
    return t;
}

// Fonts for the previews are added to the atlas between frames (ui::PreFrame).
void PreFrame() {
    if (g_fontWant.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    for (auto& id : g_fontWant) {
        if (g_fontPrev.count(id)) continue;
        std::string bytes;
        ImFont* f = nullptr;
        if (mods::FontBytes(id, bytes)) {
            void* mem = IM_ALLOC(bytes.size());
            memcpy(mem, bytes.data(), bytes.size());
            ImFontConfig cfg; cfg.FontDataOwnedByAtlas = true;
            snprintf(cfg.Name, sizeof cfg.Name, "preview %s", id.c_str());
            f = io.Fonts->AddFontFromMemoryTTF(mem, (int)bytes.size(), 22.f, &cfg);
        }
        g_fontPrev[id] = f;
    }
    g_fontWant.clear();
}

static void CursorTile(Config& c, const mods::Item* it, float tw, float th) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetCursorScreenPos();
    std::string id = it ? it->id : "";
    ImGui::PushID(id.empty() ? "default" : id.c_str());
    bool clicked = ImGui::InvisibleButton("t", ImVec2(tw, th));
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float sel = Approach(ImGui::GetItemID(), c.mods.cursor == id ? 1.f : 0.f, 14.f);
    float hv = Approach(ImGui::GetItemID() + 1, hov ? 1.f : 0.f);
    // checker-ish backdrop: half light, half dark, so the cursor can be judged on both
    ImVec2 b(a.x + tw, a.y + th - 26 * S);
    dl->AddRectFilled(a, ImVec2(a.x + tw / 2, b.y), A(IM_COL32(70, 120, 80, 255)), 10 * S, ImDrawFlags_RoundCornersTopLeft);
    dl->AddRectFilled(ImVec2(a.x + tw / 2, a.y), b, A(IM_COL32(22, 22, 26, 255)), 10 * S, ImDrawFlags_RoundCornersTopRight);
    dl->AddRectFilled(ImVec2(a.x, b.y), ImVec2(a.x + tw, a.y + th), A(Mix(IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 24), hv)), 10 * S, ImDrawFlags_RoundCornersBottom);
    dl->AddRect(a, ImVec2(a.x + tw, a.y + th), A(Mix(IM_COL32(255, 255, 255, 30), C_WHITE, sel)), 10 * S, 0, (1 + sel) * S);
    if (it) {
        auto t = CursorTex(it->id);
        float sz = 64 * S;
        // the click point is the image centre: show the arrow on the light half and the "pointer" one on the dark half
        ImVec2 c1(a.x + tw * 0.25f - 6 * S, a.y + (b.y - a.y) * 0.5f - 10 * S), c2(a.x + tw * 0.75f - 6 * S, c1.y);
        if (t.first) dl->AddImage((ImTextureID)(intptr_t)t.first, ImVec2(c1.x - sz / 2, c1.y - sz / 2), ImVec2(c1.x + sz / 2, c1.y + sz / 2));
        if (t.second) dl->AddImage((ImTextureID)(intptr_t)t.second, ImVec2(c2.x - sz / 2, c2.y - sz / 2), ImVec2(c2.x + sz / 2, c2.y + sz / 2));
    } else {
        const char* d = T("Roblox default");
        ImVec2 ts = Measure(F.tiny, F.tiny->LegacySize, d);
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + (tw - ts.x) / 2, a.y + (b.y - a.y - ts.y) / 2), C_TEXT, d);
    }
    std::string name = it ? (it->user ? it->name : std::string(T(it->name.c_str()))) : std::string(T("Default"));
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 10 * S, b.y + 5 * S), sel > 0.5f ? C_TEXT : C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, name, tw - 36 * S).c_str());
    if (sel > 0.01f) {
        ImVec2 cc(a.x + tw - 14 * S, b.y + 13 * S);
        dl->AddCircleFilled(cc, 8 * S, A(IM_COL32(255, 255, 255, (int)(255 * sel))), 16);
        dl->AddLine(ImVec2(cc.x - 3.5f * S, cc.y), ImVec2(cc.x - 1 * S, cc.y + 2.5f * S), A(IM_COL32(0, 0, 0, (int)(255 * sel))), 1.6f * S);
        dl->AddLine(ImVec2(cc.x - 1 * S, cc.y + 2.5f * S), ImVec2(cc.x + 3.5f * S, cc.y - 3 * S), A(IM_COL32(0, 0, 0, (int)(255 * sel))), 1.6f * S);
    }
    if (clicked) { c.mods.cursor = id; Dirty(); }
    if (it && it->user && hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##cm");
    if (ImGui::BeginPopup("##cm")) {
        if (ImGui::Selectable(T("Remove"))) {
            if (c.mods.cursor == id) c.mods.cursor.clear();
            mods::Remove(id); ClearCursorTex(); Dirty();
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

static void PageMods(Config& c) {
    PageHeader("Mods", "Your cursor and the font Roblox uses for all text. Applied the next time a Roblox client starts; switch back to default anytime.");

    // ---- cursors
    BeginCard("cur", "CURSOR");
    auto groups = mods::CursorGroups();
    std::vector<const char*> gl; std::vector<int> gv;
    for (size_t i = 0; i < groups.size(); ++i) { gl.push_back(groups[i].c_str()); gv.push_back((int)i); }
    Segmented("cgroup", &g_curGroup, gl.data(), gv.data(), (int)gl.size());
    ImGui::Dummy(ImVec2(0, 4 * S));
    auto all = mods::Cursors();
    float w = ImGui::GetContentRegionAvail().x;
    int cols = std::max(3, (int)(w / (150 * S)));
    float gap = 10 * S, tw = (w - gap * (cols - 1)) / cols, th = 128 * S;
    std::vector<const mods::Item*> show;
    show.push_back(nullptr);   // Roblox default first
    for (auto& it : all) if (it.group == groups[g_curGroup]) show.push_back(&it);
    for (size_t i = 0; i < show.size(); ++i) {
        if (i % cols) ImGui::SameLine(0, gap);
        CursorTile(c, show[i], tw, th);
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (groups[g_curGroup] == "Yours") {
        if (show.size() == 1) Wrapped(C_DIM, "Add any picture: PNG with a transparent background works best. Noirstrap fits it into Roblox's 64 x 64 cursor slot for you.");
        if (ToggleRow("Click point in the middle", "On for dots, rings and crosshair-like cursors. Off for arrows: the click point is the picture's top-left corner.", &c.mods.userCursorCentered))
            ClearCursorTex();
    }
    if (Button("+  Add your own", ImVec2(0, 42 * S), Btn::Ghost)) {
        std::wstring f;
        if (PickFile(L"Pick a cursor picture", { { L"Pictures", L"*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.ico" } }, f)) {
            std::string err;
            if (mods::AddCursor(f, err)) {
                c.mods.cursor = "u:" + util::Narrow(fs::path(f).filename().wstring()); g_curGroup = (int)groups.size() - 1;
                ClearCursorTex(); Dirty(); Toast("Cursor added and selected");
            } else Toast(err);
        }
    }
    ImGui::SameLine(0, 8 * S);
    Text(F.tiny, C_FAINT, "Left half: normal cursor. Right half: over something you can click. Right-click your own to remove it.");
    EndCard();

    // ---- fonts
    BeginCard("font", "FONT");
    auto fgroups = mods::FontGroups();
    std::vector<const char*> fl; std::vector<int> fv;
    for (size_t i = 0; i < fgroups.size(); ++i) { fl.push_back(fgroups[i].c_str()); fv.push_back((int)i); }
    Segmented("fgroup", &g_fontGroup, fl.data(), fv.data(), (int)fl.size());
    ImGui::Dummy(ImVec2(0, 4 * S));
    auto fonts = mods::Fonts();
    std::vector<const mods::Item*> fshow;
    fshow.push_back(nullptr);
    for (auto& it : fonts) if (it.group == fgroups[g_fontGroup]) fshow.push_back(&it);
    int fcols = 2;
    float ftw = (w - gap) / fcols, fth = 76 * S;
    for (size_t i = 0; i < fshow.size(); ++i) {
        if (i % fcols) ImGui::SameLine(0, gap);
        const mods::Item* it = fshow[i];
        std::string id = it ? it->id : "";
        ImGui::PushID(id.empty() ? "default" : id.c_str());
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 a = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("f", ImVec2(ftw, fth));
        bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float sel = Approach(ImGui::GetItemID(), c.mods.font == id ? 1.f : 0.f, 14.f);
        dl->AddRectFilled(a, ImVec2(a.x + ftw, a.y + fth), A(Mix(IM_COL32(255, 255, 255, hov ? 20 : 10), C_WHITE, sel)), 12 * S);
        dl->AddRect(a, ImVec2(a.x + ftw, a.y + fth), A(IM_COL32(255, 255, 255, 30)), 12 * S);
        ImU32 fg = Mix(C_TEXT, C_BLACK, sel), dim = Mix(C_DIM, IM_COL32(70, 70, 70, 255), sel);
        std::string name = it ? (it->user ? it->name : it->name) : std::string(T("Roblox default"));
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 14 * S, a.y + 10 * S), dim, name.c_str());
        ImFont* pf = nullptr;
        if (it) {
            auto fit = g_fontPrev.find(id);
            if (fit == g_fontPrev.end()) { if (std::find(g_fontWant.begin(), g_fontWant.end(), id) == g_fontWant.end()) g_fontWant.push_back(id); }
            else pf = fit->second;
        }
        const char* sample = "Play  ·  Inventory  ·  123";
        if (pf) dl->AddText(pf, 24 * S, ImVec2(a.x + 14 * S, a.y + 32 * S), A(fg), sample);
        else if (!it) TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.25f, ImVec2(a.x + 14 * S, a.y + 34 * S), fg, sample);
        if (clicked) { c.mods.font = id; Dirty(); }
        if (it && it->user && hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##fm");
        if (ImGui::BeginPopup("##fm")) {
            if (ImGui::Selectable(T("Remove"))) { if (c.mods.font == id) c.mods.font.clear(); mods::Remove(id); Dirty(); }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (Button("+  Add a font", ImVec2(0, 42 * S), Btn::Ghost)) {
        std::wstring f;
        if (PickFile(L"Pick a font", { { L"Fonts", L"*.ttf;*.otf" } }, f)) {
            std::string err;
            if (mods::AddFont(f, err)) { c.mods.font = "u:" + util::Narrow(fs::path(f).filename().wstring()); g_fontGroup = (int)fgroups.size() - 1; Dirty(); Toast("Font added and selected"); }
            else Toast(err);
        }
    }
    ImGui::SameLine(0, 8 * S);
    Text(F.tiny, C_FAINT, "Replaces every font in Roblox's menus and games that use the built-in fonts. Free fonts (SIL Open Font License).");
    EndCard();
}

// ------------------------------------------------------------------ developer notice
static void NoticeBody(float wrapW, bool compact) {
    float x = ImGui::GetCursorPosX();
    OfficialSource(wrapW);   // first: where to get it is the part everyone should read
    ImGui::Dummy(ImVec2(0, compact ? 8 * S : 10 * S));
    ImGui::SetCursorPosX(x);
    Wrapped(C_DIM, "Noirstrap does things most apps don't: it holds Roblox's multi-instance lock, changes your display's colours for the screen filters, draws overlays and a crosshair on top of the game, and can record replays. Antivirus software that judges programs by their behaviour, Microsoft Defender included, can mistake this for something harmful and quarantine Noirstrap even though it is safe.", x + wrapW);
    ImGui::Dummy(ImVec2(0, 4 * S));
    ImGui::SetCursorPosX(x);
    Wrapped(C_DIM, "Noirstrap never asks for your Roblox password, never reads your cookies, and only talks to Roblox's own servers.", x + wrapW);
    if (!compact) { ImGui::Dummy(ImVec2(0, 4 * S)); ImGui::SetCursorPosX(x); }
    else ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::SetCursorPosX(x);
    Wrapped(C_TEXT, "If Windows removes it: restore it from Windows Security > Protection history, then add this folder as an exclusion (Virus & threat protection > Manage settings > Exclusions):", x + wrapW);
    ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::SetCursorPosX(x);
    std::string dir = util::Narrow(util::AppDir().wstring());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 ts = MeasureRaw(F.semi, F.semi->LegacySize, dir.c_str());
    dl->AddRectFilled(p, ImVec2(p.x + std::min(wrapW, ts.x + 28 * S), p.y + 36 * S), A(IM_COL32(255, 255, 255, 14)), 8 * S);
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(p.x + 14 * S, p.y + 8 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, dir, wrapW - 28 * S).c_str());
    ImGui::Dummy(ImVec2(0, 40 * S));
    ImGui::SetCursorPosX(x);
    if (Button("Copy folder path", ImVec2(0, 40 * S), Btn::Ghost)) { ImGui::SetClipboardText(dir.c_str()); Toast("Folder path copied"); }
    ImGui::SameLine(0, 8 * S);
    if (Button("Open Windows Security", ImVec2(0, 40 * S), Btn::Ghost)) ShellExecuteW(nullptr, L"open", L"windowsdefender://threatsettings", nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::SetCursorPosX(x);
    Wrapped(C_FAINT, "Only exclude this one folder. Noirstrap never changes your antivirus settings by itself.", x + wrapW);
}
