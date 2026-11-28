#include "Media.h"
#include "Util.h"
#include "Http.h"
#include <windows.h>
#include <wincodec.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <psapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <set>

#pragma comment(lib, "windowsapp")
#pragma comment(lib, "windowscodecs")

using namespace winrt::Windows::Media::Control;
using winrt::com_ptr;

namespace media {

static std::thread g_thread;
static std::atomic<bool> g_run{false}, g_fast{false};
static std::mutex g_mx;
static std::condition_variable g_cv;
static Snapshot g_snap;
struct Pending { std::string key; Cmd c; double arg; };
static std::deque<Pending> g_cmds;
static std::map<uint64_t, Art> g_art;

double Now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void SetFast(bool on) { g_fast = on; g_cv.notify_all(); }

Snapshot Get() { std::lock_guard lk(g_mx); return g_snap; }

bool GetArt(uint64_t key, Art& out) {
    std::lock_guard lk(g_mx);
    auto it = g_art.find(key);
    if (it == g_art.end()) return false;
    out = it->second;
    return true;
}

// ------------------------------------------------------------------ names
static std::string Lower(const std::string& s) { return util::ToLower(s); }

static std::string FriendlyApp(const std::string& id) {
    std::string l = Lower(id);
    if (l.find("cinhimbnkkaeohfgghhklpknlkffjgod") != std::string::npos) return "YouTube Music";   // installed web app
    if (l.find("spotify") != std::string::npos) return "Spotify";
    if (l.find("msedge") != std::string::npos || l.find("microsoftedge") != std::string::npos) return "Edge";
    if (l.find("chrome") != std::string::npos) return "Chrome";
    if (l == "308046b0af4a39cb" || l.find("firefox") != std::string::npos) return "Firefox";
    if (l.find("operagx") != std::string::npos) return "Opera GX";
    if (l.find("opera") != std::string::npos) return "Opera";
    if (l.find("brave") != std::string::npos) return "Brave";
    if (l.find("applemusic") != std::string::npos) return "Apple Music";
    if (l.find("zunemusic") != std::string::npos) return "Media Player";
    if (l.find("tidal") != std::string::npos) return "TIDAL";
    if (l.find("deezer") != std::string::npos) return "Deezer";
    if (l.find("amazon") != std::string::npos) return "Amazon Music";
    if (l.find("vlc") != std::string::npos) return "VLC";
    if (l.find("foobar") != std::string::npos) return "foobar2000";
    std::string n = id;
    if (auto b = n.find('!'); b != std::string::npos) n = n.substr(b + 1);
    if (auto s = n.find_last_of("\\/"); s != std::string::npos) n = n.substr(s + 1);
    if (n.size() > 4 && Lower(n.substr(n.size() - 4)) == ".exe") n.resize(n.size() - 4);
    return n.empty() ? "Media" : n;
}

// Does an audio session's process (exe stem, lowercase) belong to this media app id?
static bool AudioMatches(const std::string& appIdLower, const std::string& stem) {
    if (stem.empty()) return false;
    if (appIdLower == "308046b0af4a39cb") return stem == "firefox";
    if (appIdLower.find("microsoftedge") != std::string::npos) return stem == "msedge";
    return appIdLower.find(stem) != std::string::npos;
}

static uint64_t Hash(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char ch : s) { h ^= ch; h *= 1099511628211ull; }
    return h ? h : 1;
}

// ------------------------------------------------------------------ audio (per-app volume + meters)
struct AppAudio { DWORD pid; std::string stem; com_ptr<ISimpleAudioVolume> vol; com_ptr<IAudioMeterInformation> meter; };
static std::vector<AppAudio> g_audio;
static com_ptr<IMMDeviceEnumerator> g_devEnum;

static std::string ExeStem(DWORD pid) {
    std::string r;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) r = Lower(util::Narrow(fs::path(buf).stem().wstring()));
        CloseHandle(h);
    }
    return r;
}

static void RefreshAudio() {
    g_audio.clear();
    if (!g_devEnum && FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(g_devEnum.put())))) return;
    com_ptr<IMMDevice> dev;
    if (FAILED(g_devEnum->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()))) return;
    com_ptr<IAudioSessionManager2> mgr;
    if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, mgr.put_void()))) return;
    com_ptr<IAudioSessionEnumerator> en;
    if (FAILED(mgr->GetSessionEnumerator(en.put()))) return;
    int n = 0; en->GetCount(&n);
    std::map<DWORD, std::string> stems;
    for (int i = 0; i < n; ++i) {
        com_ptr<IAudioSessionControl> ctl;
        if (FAILED(en->GetSession(i, ctl.put()))) continue;
        auto ctl2 = ctl.try_as<IAudioSessionControl2>();
        if (!ctl2) continue;
        AudioSessionState st; if (SUCCEEDED(ctl->GetState(&st)) && st == AudioSessionStateExpired) continue;
        DWORD pid = 0; ctl2->GetProcessId(&pid);
        if (!pid) continue;
        auto it = stems.find(pid);
        if (it == stems.end()) it = stems.emplace(pid, ExeStem(pid)).first;
        AppAudio a{ pid, it->second, ctl.try_as<ISimpleAudioVolume>(), ctl.try_as<IAudioMeterInformation>() };
        if (a.vol) g_audio.push_back(std::move(a));
    }
}

static void AudioFor(const std::string& appIdLower, float& vol, float& peak) {
    vol = -1; peak = 0;
    for (auto& a : g_audio) {
        if (!AudioMatches(appIdLower, a.stem)) continue;
        float v = 0, p = 0;
        if (SUCCEEDED(a.vol->GetMasterVolume(&v))) vol = std::max(vol, v);
        if (a.meter && SUCCEEDED(a.meter->GetPeakValue(&p))) peak = std::max(peak, p);
    }
}

static void SetVolumeFor(const std::string& appIdLower, float v) {
    for (auto& a : g_audio)
        if (AudioMatches(appIdLower, a.stem)) a.vol->SetMasterVolume(std::clamp(v, 0.f, 1.f), nullptr);
}

// ------------------------------------------------------------------ album art
static thread_local com_ptr<IWICImagingFactory> g_wic;   // one per thread (media reader, cover downloader)

static bool DecodeArt(const std::vector<uint8_t>& bytes, Art& out) {
    if (!g_wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(g_wic.put())))) return false;
    com_ptr<IWICStream> st;
    if (FAILED(g_wic->CreateStream(st.put())) || FAILED(st->InitializeFromMemory((BYTE*)bytes.data(), (DWORD)bytes.size()))) return false;
    com_ptr<IWICBitmapDecoder> dec;
    if (FAILED(g_wic->CreateDecoderFromStream(st.get(), nullptr, WICDecodeMetadataCacheOnDemand, dec.put()))) return false;
    com_ptr<IWICBitmapFrameDecode> fr;
    if (FAILED(dec->GetFrame(0, fr.put()))) return false;
    UINT w = 0, h = 0; fr->GetSize(&w, &h);
    if (!w || !h) return false;

    // Square crop from the middle (video thumbnails are 16:9), then scale to <= 320.
    UINT side = std::min(w, h);
    WICRect crop{ (INT)(w - side) / 2, (INT)(h - side) / 2, (INT)side, (INT)side };
    com_ptr<IWICBitmapClipper> clip;
    if (FAILED(g_wic->CreateBitmapClipper(clip.put())) || FAILED(clip->Initialize(fr.get(), &crop))) return false;
    UINT dst = std::min<UINT>(side, 320);
    com_ptr<IWICBitmapScaler> sc;
    if (FAILED(g_wic->CreateBitmapScaler(sc.put())) || FAILED(sc->Initialize(clip.get(), dst, dst, WICBitmapInterpolationModeHighQualityCubic))) return false;
    com_ptr<IWICFormatConverter> cv;
    if (FAILED(g_wic->CreateFormatConverter(cv.put())) ||
        FAILED(cv->Initialize(sc.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    out.w = out.h = (int)dst;
    out.rgba.resize((size_t)dst * dst * 4);
    if (FAILED(cv->CopyPixels(nullptr, dst * 4, (UINT)out.rgba.size(), out.rgba.data()))) return false;

    // Tiny averaged copy: bilinear upscaling on the GPU turns it into a soft ambient blur.
    const int B = 12;
    out.bw = out.bh = B;
    out.blur.assign(B * B * 4, 0);
    for (int by = 0; by < B; ++by)
        for (int bx = 0; bx < B; ++bx) {
            int x0 = bx * (int)dst / B, x1 = (bx + 1) * (int)dst / B, y0 = by * (int)dst / B, y1 = (by + 1) * (int)dst / B;
            uint64_t acc[4] = {}; int cnt = 0;
            for (int y = y0; y < y1; y += 2)
                for (int x = x0; x < x1; x += 2) {
                    const uint8_t* p = &out.rgba[((size_t)y * dst + x) * 4];
                    for (int k = 0; k < 4; ++k) acc[k] += p[k];
                    ++cnt;
                }
            for (int k = 0; k < 4; ++k) out.blur[(by * B + bx) * 4 + k] = (uint8_t)(cnt ? acc[k] / cnt : 0);
        }
    return true;
}

static bool FetchArt(const winrt::Windows::Storage::Streams::IRandomAccessStreamReference& ref, Art& out) {
    using namespace winrt::Windows::Storage::Streams;
    if (!ref) return false;
    auto stream = ref.OpenReadAsync().get();
    uint64_t size = stream.Size();
    if (size == 0 || size > 16 * 1024 * 1024) return false;
    DataReader rd(stream);
    rd.LoadAsync((uint32_t)size).get();
    std::vector<uint8_t> buf((size_t)size);
    rd.ReadBytes(buf);
    return DecodeArt(buf, out);
}

// ------------------------------------------------------------------ worker
struct Live { GlobalSystemMediaTransportControlsSession s{ nullptr }; std::string key, appIdLower; };

static void RunCommand(const Pending& p, const std::vector<Live>& live) {
    if (p.c == Cmd::RobloxVolume) { SetVolumeFor("robloxplayerbeta", (float)p.arg); return; }
    const Live* l = nullptr;
    for (auto& x : live) if (x.key == p.key) l = &x;
    if (!l) return;
    auto& s = l->s;
    switch (p.c) {
        case Cmd::PlayPause: s.TryTogglePlayPauseAsync().get(); break;
        case Cmd::Next: s.TrySkipNextAsync().get(); break;
        case Cmd::Prev: s.TrySkipPreviousAsync().get(); break;
        case Cmd::Seek: {
            auto tl = s.GetTimelineProperties();
            int64_t ticks = tl.StartTime().count() + (int64_t)(p.arg * 1e7);
            s.TryChangePlaybackPositionAsync(ticks).get();
            break;
        }
        case Cmd::Shuffle: s.TryChangeShuffleActiveAsync(p.arg != 0).get(); break;
        case Cmd::Repeat: {
            using winrt::Windows::Media::MediaPlaybackAutoRepeatMode;
            int m = (int)p.arg;
            s.TryChangeAutoRepeatModeAsync(m == 1 ? MediaPlaybackAutoRepeatMode::Track : m == 2 ? MediaPlaybackAutoRepeatMode::List
                                                                                                  : MediaPlaybackAutoRepeatMode::None).get();
            break;
        }
        case Cmd::Volume: SetVolumeFor(l->appIdLower, (float)p.arg); break;
        default: break;
    }
}

static void Thread() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    GlobalSystemMediaTransportControlsSessionManager mgr{ nullptr };
    try { mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get(); }
    catch (...) { util::Log("media: session manager unavailable"); }
    { std::lock_guard lk(g_mx); g_snap.available = (bool)mgr; }

    std::vector<Live> live;
    std::map<std::string, int> artTries;            // per track key: thumbnail attempts
    std::map<std::string, std::string> lastTrack;   // session key -> track key (history)
    double lastFull = 0, lastAudio = 0;

    while (g_run) {
        double now = Now();
        bool fast = g_fast;

        // Commands first, so the next read already shows their effect
        std::deque<Pending> cmds;
        { std::lock_guard lk(g_mx); cmds.swap(g_cmds); }
        for (auto& p : cmds) {
            try { RunCommand(p, live); } catch (...) {}
        }
        if (!cmds.empty()) lastFull = 0;

        if (now - lastAudio > (fast ? 1.0 : 3.0)) { RefreshAudio(); lastAudio = now; }

        if (mgr && now - lastFull > (fast ? 0.35 : 2.0)) {
            lastFull = now;
            std::vector<Session> out;
            std::vector<Live> nlive;
            std::vector<Track> newTracks;
            try {
                auto cur = mgr.GetCurrentSession();
                std::string curId = cur ? winrt::to_string(cur.SourceAppUserModelId()) : "";
                std::map<std::string, int> seen;
                for (auto s : mgr.GetSessions()) {
                    Session o;
                    o.appId = winrt::to_string(s.SourceAppUserModelId());
                    o.key = o.appId + "#" + std::to_string(seen[o.appId]++);
                    o.app = FriendlyApp(o.appId);
                    o.current = cur && s == cur;
                    try {
                        auto pr = s.TryGetMediaPropertiesAsync().get();
                        o.title = winrt::to_string(pr.Title());
                        o.artist = winrt::to_string(pr.Artist());
                        o.album = winrt::to_string(pr.AlbumTitle());
                        if (o.artist.empty()) o.artist = winrt::to_string(pr.AlbumArtist());
                        std::string tk = o.appId + "\n" + o.title + "\n" + o.artist + "\n" + o.album;
                        uint64_t ak = Hash(tk);
                        bool have;
                        { std::lock_guard lk(g_mx); have = g_art.count(ak) > 0; }
                        if (have) o.art = ak;
                        else if (!o.title.empty() && artTries[tk] < 4) {
                            ++artTries[tk];
                            Art a;
                            try {
                                if (FetchArt(pr.Thumbnail(), a)) {
                                    std::lock_guard lk(g_mx);
                                    if (g_art.size() > 250) g_art.clear();
                                    g_art[ak] = std::move(a);
                                    o.art = ak;
                                }
                            } catch (...) {}
                        }
                        if (artTries.size() > 200) artTries.clear();
                    } catch (...) {}

                    auto pi = s.GetPlaybackInfo();
                    using St = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
                    o.playing = pi.PlaybackStatus() == St::Playing;
                    o.paused = pi.PlaybackStatus() == St::Paused;
                    auto ctl = pi.Controls();
                    o.canPlayPause = ctl.IsPlayPauseToggleEnabled() || ctl.IsPlayEnabled() || ctl.IsPauseEnabled();
                    o.canNext = ctl.IsNextEnabled();
                    o.canPrev = ctl.IsPreviousEnabled();
                    o.canSeek = ctl.IsPlaybackPositionEnabled();
                    o.canShuffle = ctl.IsShuffleEnabled();
                    o.canRepeat = ctl.IsRepeatEnabled();
                    if (auto sh = pi.IsShuffleActive()) o.shuffle = sh.Value();
                    if (auto rp = pi.AutoRepeatMode()) {
                        using winrt::Windows::Media::MediaPlaybackAutoRepeatMode;
                        auto m = rp.Value();
                        o.repeat = m == MediaPlaybackAutoRepeatMode::Track ? 1 : m == MediaPlaybackAutoRepeatMode::List ? 2 : 0;
                    }

                    auto tl = s.GetTimelineProperties();
                    double start = tl.StartTime().count() / 1e7, end = tl.EndTime().count() / 1e7;
                    double pos = tl.Position().count() / 1e7 - start;
                    o.dur = std::max(0.0, end - start);
                    // Position is a sample taken at LastUpdatedTime; bring it up to now.
                    auto upd = tl.LastUpdatedTime();
                    double age = 0;
                    if (upd.time_since_epoch().count() > 0) {
                        age = std::chrono::duration<double>(winrt::clock::now() - upd).count();
                        if (age < 0 || age > 6 * 3600) age = 0;
                    }
                    if (o.playing) pos += age;
                    o.pos = o.dur > 0 ? std::clamp(pos, 0.0, o.dur) : std::max(0.0, pos);
                    o.stamp = Now();

                    std::string lidLower = Lower(o.appId);
                    AudioFor(lidLower, o.volume, o.peak);

                    if (o.playing && !o.title.empty()) {
                        std::string tk = o.title + "\n" + o.artist;
                        std::string& last = lastTrack[o.key];
                        if (last != tk) { last = tk; newTracks.push_back({ o.title, o.artist, o.app, o.art }); }
                    }
                    out.push_back(std::move(o));
                    nlive.push_back({ s, out.back().key, lidLower });
                }
            } catch (...) {}
            live = std::move(nlive);

            float rv, rp; AudioFor("robloxplayerbeta", rv, rp);
            std::lock_guard lk(g_mx);
            g_snap.sessions = std::move(out);
            g_snap.robloxVolume = rv; g_snap.robloxPeak = rp;
            for (auto& t : newTracks) {
                auto& h = g_snap.history;
                h.erase(std::remove_if(h.begin(), h.end(), [&](const Track& x) { return x.title == t.title && x.artist == t.artist; }), h.end());
                h.insert(h.begin(), t);
                if (h.size() > 12) h.resize(12);
            }
            // a track whose art arrived after it entered history
            for (auto& t : g_snap.history)
                if (!t.art) for (auto& s : g_snap.sessions) if (s.title == t.title && s.artist == t.artist) t.art = s.art;
        } else if (fast) {
            // Between full reads: just the audio meters, for the visualiser
            std::lock_guard lk(g_mx);
            for (auto& s : g_snap.sessions) { float v; AudioFor(Lower(s.appId), v, s.peak); if (v >= 0) s.volume = v; }
            float rv; AudioFor("robloxplayerbeta", rv, g_snap.robloxPeak);
            if (rv >= 0) g_snap.robloxVolume = rv;
        }

        std::unique_lock lk(g_mx);
        g_cv.wait_for(lk, std::chrono::milliseconds(fast ? 40 : 500), [] { return !g_run || !g_cmds.empty(); });
    }
    live.clear();
    g_audio.clear();
    g_devEnum = nullptr;
    g_wic = nullptr;
    winrt::uninit_apartment();
}

void Send(const std::string& key, Cmd c, double arg) {
    std::lock_guard lk(g_mx);
    // optimistic: the panel reacts on the same frame
    for (auto& s : g_snap.sessions) {
        if (s.key != key) continue;
        double now = Now();
        switch (c) {
            case Cmd::PlayPause: s.pos = s.Position(now); s.stamp = now; s.playing = !s.playing; s.paused = !s.playing; break;
            case Cmd::Seek: s.pos = arg; s.stamp = now; break;
            case Cmd::Shuffle: s.shuffle = arg != 0; break;
            case Cmd::Repeat: s.repeat = (int)arg; break;
            case Cmd::Volume: s.volume = (float)arg; break;
            default: break;
        }
    }
    if (c == Cmd::RobloxVolume) g_snap.robloxVolume = (float)arg;
    // collapse slider spam: only the newest volume/seek of a kind waits in the queue
    if (c == Cmd::Volume || c == Cmd::Seek || c == Cmd::RobloxVolume)
        g_cmds.erase(std::remove_if(g_cmds.begin(), g_cmds.end(), [&](const Pending& p) { return p.c == c && p.key == key; }), g_cmds.end());
    g_cmds.push_back({ key, c, arg });
    g_cv.notify_all();
}

// ------------------------------------------------------------------ covers from URLs (browser queue thumbnails)
static std::thread g_dlThread;
static std::condition_variable g_dlCv;
static std::deque<std::pair<std::string, uint64_t>> g_dlQueue;
static std::set<uint64_t> g_dlSeen;
static std::atomic<bool> g_dlRun{false};   // the downloader also serves game icons, so it outlives Start/Stop
static void DownloadThread();
static void EnsureDownloader() {
    if (g_dlRun.exchange(true)) return;
    g_dlThread = std::thread(DownloadThread);
}

uint64_t UrlArtKey(const std::string& url) { return url.empty() ? 0 : Hash("url:" + url); }

void RequestUrlArt(const std::string& url) {
    uint64_t key = UrlArtKey(url);
    if (!key) return;
    EnsureDownloader();
    std::lock_guard lk(g_mx);
    if (g_art.count(key) || g_dlSeen.count(key)) return;
    g_dlSeen.insert(key);
    g_dlQueue.emplace_back(url, key);
    g_dlCv.notify_one();
}

static void DownloadThread() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (true) {
        std::pair<std::string, uint64_t> job;
        {
            std::unique_lock lk(g_mx);
            g_dlCv.wait(lk, [] { return !g_dlRun || !g_dlQueue.empty(); });
            if (!g_dlRun) break;
            job = g_dlQueue.front();
            g_dlQueue.pop_front();
        }
        std::string body;
        if (http::Get(job.first, body) != 200 || body.empty()) continue;
        Art a;
        if (!DecodeArt(std::vector<uint8_t>(body.begin(), body.end()), a)) continue;
        std::lock_guard lk(g_mx);
        if (g_art.size() > 250) g_art.clear();
        g_art[job.second] = std::move(a);
    }
    g_wic = nullptr;
    CoUninitialize();
}

void Start() {
    if (g_run) return;
    g_run = true;
    g_thread = std::thread(Thread);
    EnsureDownloader();
}

void Stop() {
    if (!g_run) return;
    g_run = false;
    g_cv.notify_all();
    if (g_thread.joinable()) g_thread.join();
    std::lock_guard lk(g_mx);
    g_snap = {};
}

void Shutdown() {
    Stop();
    g_dlRun = false;
    g_dlCv.notify_all();
    if (g_dlThread.joinable()) g_dlThread.join();
}

}
