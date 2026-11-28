#include "Card.h"
#include "SysMonitor.h"
#include "Http.h"
#include "Util.h"
#include <algorithm>
#include <mutex>
#include <thread>
#include <atomic>
#include <map>
#include <cmath>
#include <objidl.h>
#include <shlwapi.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

#pragma comment(lib, "shlwapi")
using namespace Gdiplus;

namespace card {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static HWND g_wnd = nullptr;
static std::mutex g_mx;
static std::vector<Spec> g_incoming;
static std::vector<int> g_dismiss;
static const UINT WM_CARD_WAKE = WM_APP + 1;

// ---- state owned by the card thread
struct Live {
    Spec s;
    bool on = false;
    double shownAt = 0, hideAt = 0, closingAt = 0;   // seconds (steady clock)
    double hoverSince = 0, pausedFor = 0;
    int pressed = -1; double pressedAt = 0;
    std::vector<RECT> btnRects; RECT closeRect{};
    int hoverBtn = -1; bool hoverClose = false, hover = false;
    Bitmap* icon = nullptr;
};
static Live g_c;
static std::map<std::string, std::string> g_iconBytes;   // url -> png bytes

static double Now() {
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

static void RoundRect(GraphicsPath& p, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

static Bitmap* LoadIcon(const std::string& url) {
    if (url.empty()) return nullptr;
    auto it = g_iconBytes.find(url);
    if (it == g_iconBytes.end()) {
        std::string body;
        if (http::Get(url, body) != 200) body.clear();
        if (g_iconBytes.size() > 40) g_iconBytes.clear();
        it = g_iconBytes.emplace(url, body).first;
    }
    if (it->second.empty()) return nullptr;
    IStream* st = SHCreateMemStream((const BYTE*)it->second.data(), (UINT)it->second.size());
    if (!st) return nullptr;
    Bitmap* b = Bitmap::FromStream(st);
    st->Release();
    if (b && b->GetLastStatus() != Ok) { delete b; b = nullptr; }
    return b;
}

static HWND Anchor(const Spec& s) {
    if (s.anchor && IsWindow(s.anchor) && !IsIconic(s.anchor)) return s.anchor;
    HWND fg = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    for (auto& r : sysmon::Get().roblox) if (r.pid == pid && r.hwnd) return r.hwnd;
    return nullptr;
}

static float DpiScale(HWND a) {
    UINT d = a ? GetDpiForWindow(a) : 0;
    if (!d) { HDC dc = GetDC(nullptr); d = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc); }
    return d / 96.f;
}

static std::wstring W(const std::string& s) { return util::Widen(s); }

static std::string BodyText(const Live& c, double now) {
    std::string b = c.s.body;
    auto p = b.find("%d");
    if (p != std::string::npos) {
        int left = std::max(0, (int)std::ceil(c.s.countdown - (now - c.shownAt) - c.pausedFor));
        b.replace(p, 2, std::to_string(left));
    }
    return b;
}

static void Render(double now, const wchar_t* savePng = nullptr) {
    Live& c = g_c;
    HWND anchor = Anchor(c.s);
    const float k = DpiScale(anchor);
    const int Wd = (int)(392 * k);
    const bool hasBtns = !c.s.buttons.empty();
    const int Ht = (int)((hasBtns ? 138 : 92) * k);

    // animation: slide + fade in, fade out
    float tin = (float)std::clamp((now - c.shownAt) / 0.28, 0.0, 1.0);
    float ein = 1.f - (1.f - tin) * (1.f - tin) * (1.f - tin);
    float out = c.closingAt > 0 ? (float)std::clamp(1.0 - (now - c.closingAt) / 0.22, 0.0, 1.0) : 1.f;
    float alpha = ein * out;
    float slide = (1.f - ein) * 28 * k + (1.f - out) * 16 * k;   // slides in from the right, out to the right

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), Wd, -Ht, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    c.btnRects.clear();
    {
        Bitmap bmp(Wd, Ht, Wd * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.Clear(Color(0, 0, 0, 0));
        auto A = [&](int a) { return (BYTE)std::clamp((int)(a * alpha), 0, 255); };

        const float pad = 16 * k, r = 16 * k;
        float x0 = 4 * k, y0 = 4 * k, w = Wd - 8 * k, h = Ht - 8 * k;
        {   // soft shadow + card
            for (int i = 3; i >= 1; --i) {
                GraphicsPath sp; RoundRect(sp, x0 - i * 1.2f * k, y0 - i * 0.6f * k + 2 * k, w + i * 2.4f * k, h + i * 2.4f * k, r + i * k);
                SolidBrush sb(Color(A(22), 0, 0, 0)); g.FillPath(&sb, &sp);
            }
            GraphicsPath p; RoundRect(p, x0, y0, w, h, r);
            SolidBrush bg(Color(A(242), 14, 14, 15)); g.FillPath(&bg, &p);
            Pen line(Color(A(38), 255, 255, 255), 1.f * k); g.DrawPath(&line, &p);
        }

        FontFamily ff(L"Segoe UI");
        FontFamily ffs(L"Segoe UI Semibold");
        Font fTitle(&ffs, 15.5f * k, FontStyleRegular, UnitPixel);
        Font fBody(&ff, 13.f * k, FontStyleRegular, UnitPixel);
        Font fSub(&ff, 11.5f * k, FontStyleRegular, UnitPixel);
        Font fBtn(&ffs, 12.5f * k, FontStyleRegular, UnitPixel);
        StringFormat ell; ell.SetTrimming(StringTrimmingEllipsisCharacter); ell.SetFormatFlags(StringFormatFlagsNoWrap);

        float ix = x0 + pad, iy = y0 + pad, isz = 56 * k;
        float tx = ix;
        if (c.icon) {
            GraphicsPath ip; RoundRect(ip, ix, iy, isz, isz, 12 * k);
            g.SetClip(&ip);
            ImageAttributes ia; ColorMatrix cm = { { {1,0,0,0,0}, {0,1,0,0,0}, {0,0,1,0,0}, {0,0,0,alpha,0}, {0,0,0,0,1} } };
            ia.SetColorMatrix(&cm);
            g.DrawImage(c.icon, RectF(ix, iy, isz, isz), 0, 0, (REAL)c.icon->GetWidth(), (REAL)c.icon->GetHeight(), UnitPixel, &ia);
            g.ResetClip();
            Pen il(Color(A(30), 255, 255, 255), 1.f * k); g.DrawPath(&il, &ip);
            tx = ix + isz + 14 * k;
        } else {
            // a white dot as the "status" mark when there's no picture
            SolidBrush dot(Color(A(255), 255, 255, 255));
            g.FillEllipse(&dot, ix, iy + 6 * k, 8 * k, 8 * k);
            tx = ix + 20 * k;
        }
        float tw = x0 + w - pad - tx - 22 * k;
        SolidBrush white(Color(A(250), 244, 244, 244)), dim(Color(A(255), 150, 150, 150)), faint(Color(A(255), 100, 100, 100));
        g.DrawString(W(c.s.title).c_str(), -1, &fTitle, RectF(tx, iy - 1 * k, tw, 22 * k), &ell, &white);
        g.DrawString(W(BodyText(c, now)).c_str(), -1, &fBody, RectF(tx, iy + 21 * k, tw + 20 * k, 20 * k), &ell, &dim);
        if (!c.s.sub.empty()) g.DrawString(W(c.s.sub).c_str(), -1, &fSub, RectF(tx, iy + 39 * k, tw + 20 * k, 18 * k), &ell, &faint);

        // close (x)
        float cx = x0 + w - pad - 6 * k, cy = iy + 7 * k, cr = 5 * k;
        Pen xp(Color(A(c.hoverClose ? 255 : 120), 220, 220, 220), 1.4f * k);
        g.DrawLine(&xp, cx - cr, cy - cr, cx + cr, cy + cr);
        g.DrawLine(&xp, cx + cr, cy - cr, cx - cr, cy + cr);
        c.closeRect = { (LONG)(cx - 12 * k), (LONG)(cy - 12 * k), (LONG)(cx + 12 * k), (LONG)(cy + 12 * k) };

        // buttons, right-aligned on the bottom row
        if (hasBtns) {
            float bh = 34 * k, by = y0 + h - pad - bh, bx = x0 + w - pad;
            for (int i = (int)c.s.buttons.size() - 1; i >= 0; --i) {
                std::wstring label = W(c.s.buttons[i]);
                if (c.pressed == i) label = L"✓  " + label;
                RectF m; g.MeasureString(label.c_str(), -1, &fBtn, PointF(0, 0), &m);
                float bw = m.Width + 30 * k;
                bx -= bw;
                GraphicsPath bp; RoundRect(bp, bx, by, bw, bh, 10 * k);
                bool primary = i == 0, hov = c.hoverBtn == i;
                if (primary) { SolidBrush b(Color(A(hov ? 255 : 236), 240, 240, 240)); g.FillPath(&b, &bp); }
                else {
                    SolidBrush b(Color(A(hov ? 34 : 14), 255, 255, 255)); g.FillPath(&b, &bp);
                    Pen bl(Color(A(hov ? 90 : 40), 255, 255, 255), 1.f * k); g.DrawPath(&bl, &bp);
                }
                SolidBrush tb = primary ? SolidBrush(Color(A(255), 0, 0, 0)) : SolidBrush(Color(A(255), 230, 230, 230));
                g.DrawString(label.c_str(), -1, &fBtn, PointF(bx + 15 * k, by + (bh - m.Height) * 0.5f), &tb);
                c.btnRects.insert(c.btnRects.begin(), RECT{ (LONG)bx, (LONG)by, (LONG)(bx + bw), (LONG)(by + bh) });
                bx -= 8 * k;
            }
        }

        // time bar along the bottom edge: how long until it goes away / the countdown fires
        double total = c.s.countdown > 0 ? c.s.countdown : c.s.seconds;
        double el = (now - c.shownAt) - c.pausedFor - (c.hover ? now - c.hoverSince : 0);
        float frac = (float)std::clamp(1.0 - el / std::max(0.1, total), 0.0, 1.0);
        Pen tbar(Color(A(c.s.countdown > 0 ? 200 : 70), 255, 255, 255), 2.f * k);
        tbar.SetStartCap(LineCapRound); tbar.SetEndCap(LineCapRound);
        if (frac > 0.01f) g.DrawLine(&tbar, x0 + r, y0 + h - 1.5f * k, x0 + r + (w - r * 2) * frac, y0 + h - 1.5f * k);
        if (savePng) {   // test: write the card to a file instead of showing it
            UINT n = 0, size = 0; GetImageEncodersSize(&n, &size);
            std::vector<BYTE> buf(size); auto* enc = (ImageCodecInfo*)buf.data(); GetImageEncoders(n, size, enc);
            for (UINT i = 0; i < n; ++i) if (wcscmp(enc[i].MimeType, L"image/png") == 0) bmp.Save(savePng, &enc[i].Clsid);
        }
    }
    if (savePng) { SelectObject(mem, old); DeleteObject(dib); DeleteDC(mem); ReleaseDC(nullptr, screen); return; }

    RECT area{};
    if (anchor) {
        GetClientRect(anchor, &area);
        POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
        ClientToScreen(anchor, &tl); ClientToScreen(anchor, &br);
        area = { tl.x, tl.y, br.x, br.y };
    } else {
        MONITORINFO mi{ sizeof mi };
        GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
        area = mi.rcWork;
    }
    // bottom-right corner of the game (or of the screen)
    POINT dst{ area.right - Wd - (LONG)(18 * k) + (LONG)slide, area.bottom - Ht - (LONG)(18 * k) };
    POINT src{ 0, 0 };
    SIZE sz{ Wd, Ht };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static void Close(int button) {
    if (!g_c.on || g_c.closingAt > 0) return;
    g_c.closingAt = Now();
    if (g_c.s.onButton) {
        auto cb = g_c.s.onButton;
        g_c.s.onButton = nullptr;
        cb(button);
    }
}

static int HitButton(POINT p) {
    for (size_t i = 0; i < g_c.btnRects.size(); ++i) if (PtInRect(&g_c.btnRects[i], p)) return (int)i;
    return -1;
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: {
        POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
        bool hand = HitButton(p) >= 0 || PtInRect(&g_c.closeRect, p);
        SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    case WM_MOUSEMOVE: {
        POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
        if (!g_c.hover) {
            g_c.hover = true; g_c.hoverSince = Now();
            TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        }
        g_c.hoverBtn = HitButton(p);
        g_c.hoverClose = PtInRect(&g_c.closeRect, p) != 0;
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_c.hover) { g_c.pausedFor += Now() - g_c.hoverSince; g_c.hover = false; }
        g_c.hoverBtn = -1; g_c.hoverClose = false;
        return 0;
    case WM_LBUTTONUP: {
        POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
        if (g_c.closingAt > 0 || g_c.pressed >= 0) return 0;
        int b = HitButton(p);
        if (b >= 0) { g_c.pressed = b; g_c.pressedAt = Now(); }
        else if (PtInRect(&g_c.closeRect, p)) Close(-1);
        return 0;
    }
    case WM_CARD_WAKE: return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void Thread() {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirCard";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, L"Noirstrap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    while (g_run) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }

        std::vector<Spec> in; std::vector<int> dis;
        { std::lock_guard lk(g_mx); in.swap(g_incoming); dis.swap(g_dismiss); }
        double now = Now();
        for (int k : dis) if (g_c.on && g_c.s.kind == k && g_c.closingAt == 0) { g_c.s.onButton = nullptr; g_c.closingAt = now; }
        if (!in.empty()) {
            const Spec& s = in.back();
            if (g_c.on && g_c.closingAt == 0 && g_c.s.onButton && g_c.s.kind != s.kind) {
                auto cb = g_c.s.onButton; g_c.s.onButton = nullptr; cb(-1);   // the old card times out
            }
            delete g_c.icon;
            g_c = Live{};
            g_c.s = s;
            g_c.on = true;
            g_c.shownAt = Now();
            g_c.icon = LoadIcon(s.iconUrl);   // may take a moment; the card appears right after
            g_c.shownAt = now = Now();
        }

        if (g_c.on) {
            double el = (now - g_c.shownAt) - g_c.pausedFor - (g_c.hover ? now - g_c.hoverSince : 0);
            if (g_c.pressed >= 0 && now - g_c.pressedAt > 0.55) Close(g_c.pressed);
            else if (g_c.closingAt == 0 && g_c.s.countdown > 0 && el >= g_c.s.countdown && !g_c.hover) Close(0);
            else if (g_c.closingAt == 0 && g_c.s.countdown <= 0 && el >= g_c.s.seconds) Close(-1);
            if (g_c.closingAt > 0 && now - g_c.closingAt > 0.24) {
                ShowWindow(g_wnd, SW_HIDE);
                delete g_c.icon;
                g_c = Live{};
            } else {
                Render(now);
            }
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, g_c.on ? 16 : 500, QS_ALLINPUT);
    }
    delete g_c.icon; g_c.icon = nullptr;
    DestroyWindow(g_wnd); g_wnd = nullptr;
    GdiplusShutdown(tok);
}

void Start() { if (g_run) return; g_run = true; g_thread = std::thread(Thread); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }

void Show(const Spec& s) {
    { std::lock_guard lk(g_mx); g_incoming.push_back(s); }
    if (g_wnd) PostMessageW(g_wnd, WM_CARD_WAKE, 0, 0);
}

void Dismiss(int kind) {
    { std::lock_guard lk(g_mx); g_dismiss.push_back(kind); }
    if (g_wnd) PostMessageW(g_wnd, WM_CARD_WAKE, 0, 0);
}

void Preview(const Spec& s, const std::wstring& png) {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    g_c = Live{}; g_c.s = s; g_c.on = true;
    g_c.icon = LoadIcon(s.iconUrl);
    double now = Now();
    g_c.shownAt = now - 2.0;   // fully faded in, a bit of the timer used up
    Render(now, png.c_str());
    delete g_c.icon; g_c = Live{};
    GdiplusShutdown(tok);
}

}
