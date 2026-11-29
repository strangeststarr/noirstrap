// Included by UI.cpp: the anti-AFK panel and its Settings card, backup & restore, the official-source
// notice, and the Ctrl+K command palette.


// ------------------------------------------------------------------ toasts from worker threads
static std::mutex g_toastMx;
static std::string g_toastLater;
static void ToastLater(const std::string& s) { std::lock_guard lk(g_toastMx); g_toastLater = s; }
static void FlushToastLater() {
    std::string s;
    { std::lock_guard lk(g_toastMx); s.swap(g_toastLater); }
    if (!s.empty()) Toast(s);
}

// ------------------------------------------------------------------ official source
static void OfficialSource(float wrapW) {
    float x = ImGui::GetCursorPosX();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 top = ImGui::GetCursorScreenPos();
    ImGui::SetCursorPosX(x + 14 * S);
    ImGui::BeginGroup();
    Text(F.semi, C_TEXT, "Only download Noirstrap from its official GitHub page.");
    std::string url = setup::kOfficialUrl;
    if (!url.empty()) {
        std::string show = url;
        for (const char* p : { "https://", "http://" }) if (show.rfind(p, 0) == 0) show = show.substr(strlen(p));
        Text(F.semi, C_TEXT, "%s", show.c_str());
    }
    Wrapped(C_DIM, "Copies on other websites, forks and YouTube videos don't come from the developer and can hide malware. To check a copy, run certutil -hashfile Noirstrap.exe SHA256 and compare the result with the official release page (Settings > About has the exact command).", x + wrapW);
    ImGui::EndGroup();
    float y1 = ImGui::GetItemRectMax().y;
    dl->AddRectFilled(ImVec2(top.x, top.y + 2 * S), ImVec2(top.x + 3 * S, y1), A(C_WHITE), 2 * S);   // accent bar
    if (!url.empty()) {
        ImGui::Dummy(ImVec2(0, 4 * S));
        ImGui::SetCursorPosX(x + 14 * S);
        if (Button("Open official page", ImVec2(0, 40 * S), Btn::Ghost)) ShellExecuteW(nullptr, L"open", util::Widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// The exe's SHA-256, so anyone can check their copy against the official release.
static void FingerprintRow() {
    std::string h = setup::SelfHash();
    Text(F.tiny, C_DIM, "FINGERPRINT (SHA-256)");
    if (h.empty()) { Text(F.tiny, C_FAINT, "Working it out..."); return; }
    float avail = ImGui::GetContentRegionAvail().x;
    float bw = std::max(84 * S, Measure(F.semi, F.semi->LegacySize, "Copy").x + 32 * S);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + avail - bw - 8 * S, p.y + 40 * S), A(IM_COL32(255, 255, 255, 12)), 8 * S);
    std::string shown = Ellipsize(F.tiny, F.tiny->LegacySize, h, avail - bw - 36 * S);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + 14 * S, p.y + 12 * S), C_TEXT, shown.c_str());
    ImGui::SetCursorScreenPos(ImVec2(p.x + avail - bw, p.y));
    if (Button("Copy", ImVec2(bw, 40 * S), Btn::Ghost)) { ImGui::SetClipboardText(h.c_str()); Toast("Fingerprint copied"); }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 46 * S));
    ImGui::Dummy(ImVec2(0, 0));
    // The number above comes from this copy itself, so a tampered copy could show a fake one.
    // The real check is done by Windows, outside Noirstrap.
    Wrapped(C_TEXT, "Don't trust the number above on its own: a tampered copy could show a fake one. Check the file with Windows instead:");
    ImGui::Dummy(ImVec2(0, 2 * S));
    std::string cmd = "certutil -hashfile \"" + util::Narrow(util::ExePath().wstring()) + "\" SHA256";
    float cbw = std::max(84 * S, Measure(F.semi, F.semi->LegacySize, "Copy command").x + 32 * S);
    ImVec2 q = ImGui::GetCursorScreenPos();
    dl->AddRectFilled(q, ImVec2(q.x + avail - cbw - 8 * S, q.y + 40 * S), A(IM_COL32(255, 255, 255, 12)), 8 * S);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(q.x + 14 * S, q.y + 12 * S), C_TEXT, Ellipsize(F.tiny, F.tiny->LegacySize, cmd, avail - cbw - 36 * S).c_str());
    ImGui::SetCursorScreenPos(ImVec2(q.x + avail - cbw, q.y));
    if (Button("Copy command", ImVec2(cbw, 40 * S), Btn::Ghost)) { ImGui::SetClipboardText(cmd.c_str()); Toast("Command copied"); }
    ImGui::SetCursorScreenPos(ImVec2(q.x, q.y + 46 * S));
    ImGui::Dummy(ImVec2(0, 0));
    Wrapped(C_FAINT, "Paste it in Command Prompt or PowerShell. The result must match the fingerprint on the official release page. If it doesn't, this copy was changed by someone else: delete it.");
}

// ------------------------------------------------------------------ anti-AFK
static void AfkCard(Config& c) {
    BeginCard("afk", "ANTI-AFK");
    bool was = c.afk.enabled;
    ToggleRow("Anti-AFK", "An in-game panel that keeps your character moving, for games where being AFK is part of the game.", &c.afk.enabled);
    if (was && !c.afk.enabled) afk::End();
    {   // disclaimer, with an accent bar
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 top = ImGui::GetCursorScreenPos();
        float x = ImGui::GetCursorPosX();
        ImGui::SetCursorPosX(x + 14 * S);
        ImGui::BeginGroup();
        Text(F.semi, C_TEXT, "Not a cheat");
        Wrapped(C_DIM, "It only presses movement keys, gives no advantage and isn't meant to be used as a cheat. Follow each game's rules: how you use it is up to you.",
                x + ImGui::GetContentRegionAvail().x);
        ImGui::EndGroup();
        dl->AddRectFilled(ImVec2(top.x, top.y + 2 * S), ImVec2(top.x + 3 * S, ImGui::GetItemRectMax().y), A(C_WHITE), 2 * S);
    }
    if (c.afk.enabled && afk::Target()) {   // live status, so it's never forgotten
        ImGui::Dummy(ImVec2(0, 6 * S));
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float pulse = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f);
        dl->AddCircleFilled(ImVec2(p.x + 5 * S, p.y + 10 * S), (4 + 3 * pulse) * S, A(IM_COL32(255, 255, 255, (int)(45 * pulse))), 16);
        dl->AddCircleFilled(ImVec2(p.x + 5 * S, p.y + 10 * S), 4 * S, A(C_WHITE), 16);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * S);
        int secs = afk::SecondsToNudge();
        afk::State st = afk::GetState();
        std::string line;
        if (st == afk::State::Background && afk::WaitingForQuiet()) line = T("Running in the background · waiting for you to pause");
        else if (st == afk::State::Background && secs >= 0) {
            char b[64]; snprintf(b, sizeof b, "%d:%02d", secs / 60, secs % 60);
            line = Fmt1("Running in the background · next nudge in %s", b);
        } else line = T(st == afk::State::Running ? "Running" : "Paused until you're back in that window");
        Text(F.semi, C_TEXT, "%s", line.c_str());
        ImGui::SetCursorPosX(ImGui::GetCursorPosX());
        if (Button("Stop anti-AFK", ImVec2(0, 40 * S), Btn::Ghost)) afk::End();
    }
    if (c.afk.enabled) {
        ImGui::Dummy(ImVec2(0, 6 * S));
        Text(F.semi, C_TEXT, "Open it in game with");
        const char* k[] = { "Alt + A", "Alt + Q", "Ctrl + Shift + A" }; const int v[] = { 0, 1, 2 };
        Segmented("afkkey", &c.afk.key, k, v, 3);
    }
    EndCard();
}

// Hold time per Roblox window ("Roblox #2" keeps its value between sessions, saved in settings).
static void AfkHoldRow(Config& c, int index, bool main) {
    std::string key = std::to_string(index);
    auto it = c.afk.holds.find(key);
    if (it == c.afk.holds.end()) it = c.afk.holds.emplace(key, main ? c.afk.holdSec : c.afk.tapSec).first;
    std::string label = "Roblox #" + key;
    SliderRow(label.c_str(), &it->second, 0.05f, 5.f, it->second < 1 ? "%.2f s" : "%.1f s", 110);
}

void DrawAfk() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##afk");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float t = EaseOut(Since(g_animT0) / 0.3f);
    const float W = io.DisplaySize.x, H = io.DisplaySize.y, now = (float)ImGui::GetTime();
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, IM_COL32(255, 255, 255, 40));
    std::lock_guard lk(config::Mutex());
    Config& c = config::Get();

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    const float pad = 24 * S;
    Logo(dl, ImVec2(pad + 16 * S, 34 * S), 32 * S, t, 0.f);
    dl->AddText(F.title, F.title->LegacySize * S * 0.8f, ImVec2(pad + 42 * S, 20 * S), A(C_TEXT), T("Anti-AFK"));
    char hint[64]; snprintf(hint, sizeof hint, T("%s or Esc to close"), hotkeys::AfkComboName(c.afk.key));
    dl->AddText(F.tiny, F.tiny->LegacySize * S, ImVec2(pad, 62 * S), A(C_DIM), hint);

    HWND game = app::PanelGame();
    const bool running = afk::Target() != nullptr;
    const bool here = running && afk::Target() == game;

    // status: a ring that orbits while it's on
    ImVec2 rc(W * 0.5f, 150 * S);
    float R = 34 * S;
    dl->AddCircle(rc, R, A(IM_COL32(255, 255, 255, 30)), 64, 1.5f * S);
    float on = Approach(ImGui::GetID("afkon"), running ? 1.f : 0.f, 8.f);
    if (on > 0.01f) {
        float a0 = now * 2.2f;
        dl->PathArcTo(rc, R, a0, a0 + 1.6f, 32);
        dl->PathStroke(A(IM_COL32(255, 255, 255, (int)(255 * on))), 0, 2.2f * S);
        dl->PathArcTo(rc, R + 7 * S, -a0 * 0.6f, -a0 * 0.6f + 0.7f, 20);
        dl->PathStroke(A(IM_COL32(255, 255, 255, (int)(70 * on))), 0, 1.2f * S);
    }
    {   // the pattern, drawn in the middle: a little circle path or W/S
        ImU32 col = A(Mix(C_DIM, C_WHITE, on));
        if (c.afk.mode == 0) {
            float a = running ? now * 2.f : 0.f;
            dl->AddCircle(rc, 12 * S, A(IM_COL32(255, 255, 255, 50)), 32, 1.2f * S);
            dl->AddCircleFilled(ImVec2(rc.x + std::cos(a) * 12 * S, rc.y + std::sin(a) * 12 * S), 3.5f * S, col, 12);
        } else {
            bool wUp = !running || std::fmod(now, 2.f) < 1.f;
            const char* l = wUp ? "W" : "S";
            ImVec2 ls = MeasureRaw(F.semi, F.semi->LegacySize * 1.2f, l);
            TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.2f, ImVec2(rc.x - ls.x * 0.5f, rc.y - ls.y * 0.5f), col, l);
        }
    }
    {
        const char* st = !running ? "Off" : here ? "On" : "On in another window";
        ImVec2 ss = Measure(F.semi, F.semi->LegacySize, st);
        TextAt(dl, F.semi, F.semi->LegacySize, ImVec2((W - ss.x) * 0.5f, rc.y + R + 12 * S), running ? C_TEXT : C_DIM, st);
        // which client this panel is over
        std::string who;
        for (auto& r : sysmon::Get().roblox)
            if (r.hwnd == game) {
                who = "Roblox #" + std::to_string(r.index);
                games::Client gc;
                if (games::ClientFor(r.pid, gc) && gc.inGame && gc.universeId) {
                    std::string n = games::GameInfo(gc.universeId).name;
                    if (!n.empty()) who += "  ·  " + n;
                }
            }
        if (!who.empty()) {
            who = Ellipsize(F.tiny, F.tiny->LegacySize, who, W - pad * 2);
            ImVec2 ws = MeasureRaw(F.tiny, F.tiny->LegacySize, who.c_str());
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2((W - ws.x) * 0.5f, rc.y + R + 36 * S), C_FAINT, who.c_str());
        }
    }

    ImGui::SetCursorPos(ImVec2(0, rc.y + R + 66 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, 0));
    ImGui::BeginChild("##afkbody", ImVec2(W, H - (rc.y + R + 66 * S)), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    Text(F.tiny, C_DIM, "PATTERN");
    {
        const char* m[] = { "Circle", "W + S" }; const int v[] = { 0, 1 };
        Segmented("afkmode", &c.afk.mode, m, v, 2);
    }
    ImGui::PushFont(F.tiny, F.tiny->LegacySize);
    Wrapped(C_DIM, c.afk.mode == 0 ? "Holds the Left and Up arrow keys, so your character walks in circles."
                                   : "Holds W, waits, holds S, waits, and repeats.");
    ImGui::PopFont();
    // the main client (this one, or the one anti-AFK is running in) and the others, by "Roblox #N"
    HWND mainWnd = afk::Target() ? afk::Target() : game;
    int mainIdx = 0;
    std::vector<int> otherIdx;
    for (auto& r : sysmon::Get().roblox) {
        if (!r.hwnd || !IsWindowVisible(r.hwnd)) continue;
        if (r.hwnd == mainWnd) mainIdx = r.index; else otherIdx.push_back(r.index);
    }
    std::sort(otherIdx.begin(), otherIdx.end());
    if (c.afk.mode == 1) {
        ImGui::Dummy(ImVec2(0, 2 * S));
        Text(F.tiny, C_DIM, "HOLD W / S");
        if (mainIdx) AfkHoldRow(c, mainIdx, true);
        else SliderRow("Hold", &c.afk.holdSec, 0.05f, 5.f, c.afk.holdSec < 1 ? "%.2f s" : "%.1f s", 110);
        SliderRow("Interval", &c.afk.intervalSec, 0.2f, 120.f, c.afk.intervalSec < 10 ? "%.1f s" : "%.0f s", 110);
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    ToggleRow("Keep it going while I use other apps", "Every few minutes it brings this window up for about a second, moves your character and puts you straight back. It never switches while you're busy: it waits until you've been still for 3 seconds, and hands back at once if you move the mouse.", &c.afk.background);
    if (c.afk.background) SliderRow("Every", &c.afk.nudgeMin, 1.f, 15.f, "%.0f min", 110);
    {
        int n = 0;
        for (auto& r : sysmon::Get().roblox) if (r.hwnd && r.hwnd != game && IsWindowVisible(r.hwnd)) ++n;
        char d[200];
        snprintf(d, sizeof d, T("Every few minutes your other Roblox windows (%d right now) each get a quick W then S, then you're back in this one, always between two of its presses. Only while you've been still for 3 seconds."), n);
        ToggleRow("Keep my other clients awake too", d, &c.afk.others);
    }
    if (c.afk.others) {
        SliderRow("Tap every", &c.afk.othersMin, 0.5f, 15.f, c.afk.othersMin < 10 ? "%.1f min" : "%.0f min", 110);
        if (otherIdx.empty()) Text(F.tiny, C_FAINT, "Open another Roblox window to set how long it's tapped.");
        for (int i : otherIdx) AfkHoldRow(c, i, false);
        ImGui::PushFont(F.tiny, F.tiny->LegacySize);
        Wrapped(C_FAINT, "Every visit goes forward and back, so nobody drifts off. Saved per window number.");
        ImGui::PopFont();
    }

    float bh = 48 * S, by = ImGui::GetWindowHeight() - bh - 58 * S;
    ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY() + 8 * S, by));
    float bw = ImGui::GetContentRegionAvail().x;
    if (!running) {
        if (Button("Start", ImVec2(bw, bh), Btn::Primary, game != nullptr) && game) {
            afk::Begin(game);
            card::Spec sp; sp.kind = card::kInfo; sp.title = T("Anti-AFK on");
            char b[96]; snprintf(b, sizeof b, T("%s again to stop"), hotkeys::AfkComboName(c.afk.key)); sp.body = b;
            sp.seconds = 3; sp.anchor = game;
            card::Show(sp);
            app::ClosePanel();   // focus goes back to the game, and it starts
        }
    } else if (Button("Stop", ImVec2(bw, bh), Btn::Ghost)) afk::End();
    ImGui::PushFont(F.tiny, F.tiny->LegacySize);
    Wrapped(C_FAINT, c.afk.background ? "Only presses keys while this Roblox window is in front, including during a nudge. A game in exclusive fullscreen may minimize for a moment. Same key again stops it."
                                      : "Only presses keys in this Roblox window, and only while it's in front. Switch away and it pauses. Same key again stops it.");
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();

    TitleButtons(W, false);
    DrawToast(0);
    ImGui::End();
}

// ------------------------------------------------------------------ backup & restore
static bool PickSaveFile(const wchar_t* title, const std::wstring& name, std::wstring& out) {
    IFileSaveDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
    DWORD o = 0; d->GetOptions(&o);
    d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
    d->SetTitle(util::Widen(T(util::Narrow(title))).c_str());
    COMDLG_FILTERSPEC f[] = { { L"Noirstrap backup", L"*.json" } };
    d->SetFileTypes(1, f);
    d->SetDefaultExtension(L"json");
    d->SetFileName(name.c_str());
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

static void ExportBackup() {
    time_t now = time(nullptr); tm lt{}; localtime_s(&lt, &now);
    wchar_t name[64]; swprintf_s(name, L"Noirstrap backup %04d-%02d-%02d.json", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    std::wstring path;
    if (!PickSaveFile(L"Save a backup", name, path)) return;
    config::Save();
    std::string err;
    Toast(backup::Export(path, err) ? std::string("Backup saved") : err);
}

static void BackupCard() {
    BeginCard("backup", "BACKUP");
    Wrapped(C_DIM, "Your settings, per-game profiles, game history, favorites and your own cursors and fonts in one file. Restore it on any PC.");
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (Button("Export backup", ImVec2(0, 40 * S), Btn::Ghost)) ExportBackup();
    ImGui::SameLine(0, 8 * S);
    if (Button("Restore backup", ImVec2(0, 40 * S), Btn::Ghost)) {
        std::wstring f;
        if (PickFile(L"Pick a backup", { { L"Noirstrap backup", L"*.json" } }, f)) {
            std::string err;
            if (backup::Stage(f, err)) ImGui::OpenPopup("##restore");
            else Toast(err);
        }
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(440 * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 24 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(16, 16, 17, 250));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 150));
    if (ImGui::BeginPopupModal("##restore", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        Text(F.semi, C_TEXT, "Restore this backup?");
        ImGui::Dummy(ImVec2(0, 2 * S));
        Wrapped(C_DIM, "Your current settings, history and own cursors and fonts are replaced. Noirstrap restarts to load it.");
        ImGui::Dummy(ImVec2(0, 10 * S));
        float w = (ImGui::GetContentRegionAvail().x - 8 * S) * 0.5f;
        if (Button("Restore", ImVec2(w, 44 * S))) { ImGui::CloseCurrentPopup(); app::Restart(); }
        ImGui::SameLine(0, 8 * S);
        if (Button("Cancel", ImVec2(w, 44 * S), Btn::Ghost)) {
            std::error_code ec; fs::remove(util::AppDir() / L"restore.pending", ec);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    EndCard();
}

// ------------------------------------------------------------------ command palette (Ctrl+K)
struct PalItem { std::string label, hint, keys; std::function<void()> run; };
static bool g_palFocus = false;
static std::string g_palQuery;
static int g_palSel = 0;
static double g_palT0 = 0;
static std::function<void()> g_palPending;   // runs at the start of the next frame, outside the page code

static void OpenPalette() { g_palOpen = true; g_palFocus = true; g_palQuery.clear(); g_palSel = 0; g_palT0 = ImGui::GetTime(); }
bool PaletteOpen() { return g_palOpen; }
void TestOpenPalette(const std::string& q) { OpenPalette(); g_palQuery = q; g_palT0 = -10; }

static std::string Lower(std::string s) { for (auto& ch : s) ch = (char)tolower((unsigned char)ch); return s; }

static std::vector<PalItem> PaletteItems() {
    std::vector<PalItem> v;
    auto go = [](int page) { return [page] { g_page = page; g_pageT0 = ImGui::GetTime(); }; };
    const char* pageHint = T("Page");
    // actions first (they show when the box is empty)
    v.push_back({ T("Launch Roblox"), T("Action"), "play start open", [] { launcher::Queue(""); } });
    v.push_back({ T("Arrange windows: grid"), T("Action"), "tile layout instances", [] { Toast(sysmon::Arrange(0) ? "Windows arranged" : "No Roblox windows to arrange"); } });
    v.push_back({ T("Arrange windows: side by side"), T("Action"), "tile layout columns", [] { Toast(sysmon::Arrange(1) ? "Windows arranged" : "No Roblox windows to arrange"); } });
    v.push_back({ T("Arrange windows: main + side"), T("Action"), "tile layout", [] { Toast(sysmon::Arrange(2) ? "Windows arranged" : "No Roblox windows to arrange"); } });
    v.push_back({ T("Show / hide the overlay"), T("Action"), "stats fps cpu gpu", [] { overlay::Toggle(); } });
    v.push_back({ T("Show / hide the crosshair"), T("Action"), "aim", [] { crosshair::Toggle(); } });
    v.push_back({ T("Start / pause the stopwatch or timer"), T("Action"), "speedrun stopwatch timer countdown clock", [] { speedrun::StartPause(); } });
    v.push_back({ T("Reset the stopwatch or timer"), T("Action"), "speedrun stopwatch timer countdown clock", [] { speedrun::Reset(); } });
    v.push_back({ T("Screen filters on / off"), T("Action"), "gamma brightness", [] {
        std::lock_guard lk(config::Mutex()); config::Get().filtersEnabled = !config::Get().filtersEnabled; Dirty(); } });
    v.push_back({ T("Check for a Roblox update"), T("Action"), "version", [] { launcher::QueueUpdateCheck(); Toast("Checking for a new Roblox release"); } });
    v.push_back({ T("Export backup"), T("Action"), "save settings", [] { ExportBackup(); } });
    v.push_back({ T("Open clips folder"), T("Action"), "replay videos", [] { util::OpenInExplorer(replay::Folder()); } });
    v.push_back({ T("Open data folder"), T("Action"), "files", [] { util::OpenInExplorer(util::AppDir()); } });
    v.push_back({ T("What's new"), T("Action"), "changelog updates version", [] { app::OpenWhatsNew(); } });
    for (int i = 0; i < kPageCount; ++i) v.push_back({ T(kPages[i]), pageHint, "", go(i) });
    struct S2 { const char* label; int page; const char* keys; };
    const S2 settings[] = {
        { "Multi-instance", kInstances, "accounts alts" }, { "Unlock FPS", kPerformance, "framerate cap" }, { "Graphics quality", kPerformance, "renderer textures" },
        { "Screen filters", kFilters, "gamma" }, { "Performance overlay", kOverlay, "stats" }, { "Crosshair", kOverlay, "aim" }, { "Stopwatch and timer", kOverlay, "speedrun stopwatch countdown clock milliseconds" },
        { "Music panel", kOverlay, "spotify youtube" }, { "Instant replay", kReplay, "clips record" }, { "Cursor", kMods, "mouse" },
        { "Font", kMods, "text" }, { "Auto-reconnect", kGames, "rejoin disconnect" }, { "Server card", kGames, "region" },
        { "Crash card", kGames, "crashed" }, { "Game history", kGames, "played favorites" }, { "Nickname", kSettings, "name" },
        { "Language", kSettings, "spanish english" }, { "Default launcher", kSettings, "links" }, { "Discord presence", kSettings, "rich" },
        { "Anti-AFK", kOverlay, "afk idle macro" }, { "Backup", kSettings, "restore export" }, { "Auto-update Roblox", kSettings, "version" },
        { "Antivirus", kSettings, "defender safety" }, { "Uninstall Noirstrap", kSettings, "remove" }, { "Themes", kThemes, "colors colours dark light style look custom" }, { "Light mode", kThemes, "paper white" },
    };
    for (auto& st : settings) v.push_back({ T(st.label), T(kPages[st.page]), st.keys, go(st.page) });
    for (auto& g : games::History())
        if (g.placeId && !g.name.empty()) {
            uint64_t place = g.placeId; std::string name = g.name;
            v.push_back({ Fmt1("Play %s", name), T("Game"), "", [place, name] { launcher::Queue(games::PlayUri(place)); Toast(Fmt1("Launching %s", name)); } });
        }
    return v;
}

static int PalScore(const PalItem& it, const std::string& q) {
    if (q.empty()) return 1;
    std::string l = Lower(it.label), all = l + " " + Lower(it.hint) + " " + it.keys;
    if (l.rfind(q, 0) == 0) return 4;
    if (l.find(" " + q) != std::string::npos) return 3;
    if (l.find(q) != std::string::npos) return 2;
    // every word somewhere
    size_t a = 0; bool every = true;
    while (a < q.size()) {
        size_t b = q.find(' ', a); if (b == std::string::npos) b = q.size();
        if (b > a && all.find(q.substr(a, b - a)) == std::string::npos) { every = false; break; }
        a = b + 1;
    }
    return every ? 1 : 0;
}

static void RunPalettePending() {
    if (g_palPending) { auto f = std::move(g_palPending); g_palPending = nullptr; f(); }
}

static void CommandPalette() {
    ImGuiIO& io = ImGui::GetIO();
    if (!g_palOpen) return;
    const float t = EaseOut(Since(g_palT0) / 0.18f);
    const ImVec2 D = io.DisplaySize;
    // dim layer: a click outside closes
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(D);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, (int)(140 * t)));
    ImGui::Begin("##paldim", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) && Since(g_palT0) > 0.1f) g_palOpen = false;
    ImGui::End();

    const float w = std::min(620 * S, D.x - 80 * S), rowH = 44 * S;
    const int maxRows = 8;
    std::string q = Lower(g_palQuery);
    while (!q.empty() && q.back() == ' ') q.pop_back();
    auto all = PaletteItems();
    std::vector<std::pair<int, int>> hits;   // score, index
    for (int i = 0; i < (int)all.size(); ++i) { int s = PalScore(all[i], q); if (s) hits.push_back({ s, i }); }
    std::stable_sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first > b.first; });
    if ((int)hits.size() > maxRows) hits.resize(maxRows);
    g_palSel = hits.empty() ? 0 : std::clamp(g_palSel, 0, (int)hits.size() - 1);

    float h = 64 * S + std::max(1, (int)hits.size()) * rowH + 14 * S;
    ImGui::SetNextWindowPos(ImVec2((D.x - w) * 0.5f, 96 * S - (1 - t) * 10 * S));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10 * S, 10 * S));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(18, 18, 19, 252));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(255, 255, 255, 40));
    ImGui::Begin("##palette", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();

    // search box with a magnifier
    ImVec2 mc(o.x + 30 * S, o.y + 36 * S);
    dl->AddCircle(ImVec2(mc.x - 2 * S, mc.y - 2 * S), 6.5f * S, A(C_DIM), 20, 1.6f * S);
    dl->AddLine(ImVec2(mc.x + 2.8f * S, mc.y + 2.8f * S), ImVec2(mc.x + 7 * S, mc.y + 7 * S), A(C_DIM), 1.8f * S);
    ImGui::SetCursorPos(ImVec2(46 * S, 14 * S));
    ImGui::SetNextItemWidth(w - 56 * S - 70 * S);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
    ImGui::PushFont(F.semi, F.semi->LegacySize * 1.12f);
    if (g_palFocus) { ImGui::SetKeyboardFocusHere(); g_palFocus = false; }
    std::string before = g_palQuery;
    bool enter = ImGui::InputTextWithHint("##palq", T("Search settings, pages and games"), &g_palQuery, ImGuiInputTextFlags_EnterReturnsTrue);
    if (g_palQuery != before) g_palSel = 0;
    // keep typing in the box, but never while the mouse is busy with a row (that would swallow the click)
    if (!ImGui::IsItemActive() && !enter && g_palOpen && !ImGui::IsMouseDown(0) && !ImGui::IsMouseReleased(0)) g_palFocus = true;
    ImGui::PopFont();
    ImGui::PopStyleColor(3);
    {   // "Esc" key chip on the right
        const char* esc = "Esc";
        ImVec2 es = MeasureRaw(F.tiny, F.tiny->LegacySize, esc);
        ImVec2 a(o.x + w - 22 * S - es.x - 14 * S, o.y + 25 * S), b(o.x + w - 22 * S, o.y + 47 * S);
        dl->AddRect(a, b, A(IM_COL32(255, 255, 255, 50)), 6 * S);
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 7 * S, a.y + 4 * S), C_DIM, esc);
    }
    dl->AddLine(ImVec2(o.x, o.y + 60 * S), ImVec2(o.x + w, o.y + 60 * S), A(C_LINE));

    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) g_palSel = std::min(g_palSel + 1, std::max(0, (int)hits.size() - 1));
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) g_palSel = std::max(g_palSel - 1, 0);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) g_palOpen = false;

    float y = 66 * S;
    int run = -1;
    if (hits.empty()) TextAt(dl, F.body, F.body->LegacySize, ImVec2(o.x + 22 * S, o.y + y + 12 * S), C_DIM, "Nothing matches that.");
    for (int r = 0; r < (int)hits.size(); ++r) {
        const PalItem& it = all[hits[r].second];
        ImGui::SetCursorPos(ImVec2(6 * S, y));
        ImGui::PushID(r);
        bool clicked = ImGui::InvisibleButton("row", ImVec2(w - 12 * S, rowH - 4 * S));
        if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) g_palSel = r;
        ImGui::PopID();
        if (clicked) g_palSel = r;                                                  // click selects
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) run = r;     // double-click runs
        float sel = Approach(ImGui::GetID(("palrow" + std::to_string(r)).c_str()), g_palSel == r ? 1.f : 0.f, 22.f);
        ImVec2 a(o.x + 6 * S, o.y + y), b(o.x + w - 6 * S, o.y + y + rowH - 4 * S);
        if (sel > 0.01f) {
            dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, (int)(18 * sel))), 10 * S);
            dl->AddRectFilled(ImVec2(a.x, a.y + 10 * S), ImVec2(a.x + 3 * S, b.y - 10 * S), A(IM_COL32(255, 255, 255, (int)(255 * sel))), 2 * S);
        }
        std::string lab = Ellipsize(F.semi, F.semi->LegacySize, it.label, w * 0.62f);
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(a.x + 18 * S + sel * 3 * S, a.y + (rowH - 4 * S - F.semi->LegacySize * S) * 0.5f - 1 * S), Mix(C_DIM, C_TEXT, 0.6f + 0.4f * sel), lab.c_str());
        ImVec2 hs = MeasureRaw(F.tiny, F.tiny->LegacySize, it.hint.c_str());
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(b.x - 16 * S - hs.x, a.y + (rowH - 4 * S - hs.y) * 0.5f), C_FAINT, it.hint.c_str());
        y += rowH;
    }
    if ((enter || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) && !hits.empty()) run = g_palSel;
    if (run >= 0) { g_palPending = all[hits[run].second].run; g_palOpen = false; }

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(4);
}
