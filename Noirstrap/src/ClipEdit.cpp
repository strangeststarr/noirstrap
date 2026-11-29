// Clip editor: playback through IMFMediaEngine in frame-server mode (it decodes picture and sound
// and keeps them in sync; each UI frame copies the current picture into a texture ImGui draws),
// and trimming through Source Reader -> Sink Writer (decode, optional downscale, re-encode).
#include <unknwn.h>
#include "ClipEdit.h"
#include "App.h"
#include "Util.h"
#include <windows.h>
#include <d3d11_4.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mfmediaengine.h>
#include <mferror.h>
#include <shlobj.h>
#include <codecapi.h>
#include <winrt/base.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "mfplat")
#pragma comment(lib, "mfuuid")
#pragma comment(lib, "mfreadwrite")

namespace fs = std::filesystem;
using winrt::com_ptr;

namespace clipedit {

// ------------------------------------------------------------------ playback
struct Notify : IMFMediaEngineNotify {
    std::atomic<ULONG> refs{1};
    std::atomic<bool> loaded{false}, failed{false};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IMFMediaEngineNotify)) { *p = static_cast<IMFMediaEngineNotify*>(this); AddRef(); return S_OK; }
        *p = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --refs; if (!r) delete this; return r; }
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD e, DWORD_PTR, DWORD) override {
        if (e == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) loaded = true;
        if (e == MF_MEDIA_ENGINE_EVENT_ERROR) failed = true;
        return S_OK;
    }
};

static com_ptr<IMFMediaEngine> g_eng;
static Notify* g_notify = nullptr;
static com_ptr<IMFDXGIDeviceManager> g_mgr;
static UINT g_mgrToken = 0;
static com_ptr<ID3D11Texture2D> g_tex;
static com_ptr<ID3D11ShaderResourceView> g_srv;
static int g_tw = 0, g_th = 0;
static bool g_haveFrame = false;
static fs::path g_path;
static std::string g_err;
static bool g_mfUp = false;

static void MfUp() { if (!g_mfUp) { MFStartup(MF_VERSION); g_mfUp = true; } }

void Close() {
    if (g_eng) { g_eng->Pause(); g_eng->Shutdown(); g_eng = nullptr; }
    if (g_notify) { g_notify->Release(); g_notify = nullptr; }
    g_srv = nullptr; g_tex = nullptr; g_tw = g_th = 0; g_haveFrame = false;
    g_path.clear(); g_err.clear();
}

bool Open(const fs::path& clip) {
    Close();
    g_path = clip;
    MfUp();
    ID3D11Device* dev = app::Device();
    if (!dev) { g_err = "No graphics device"; return false; }
    if (!g_mgr) {
        // the media engine decodes on its own threads with our device
        if (auto mt = winrt::com_ptr<ID3D10Multithread>(); SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(mt.put())))) mt->SetMultithreadProtected(TRUE);
        if (FAILED(MFCreateDXGIDeviceManager(&g_mgrToken, g_mgr.put())) || FAILED(g_mgr->ResetDevice(dev, g_mgrToken))) {
            g_mgr = nullptr; g_err = "Video playback isn't available on this graphics card"; return false;
        }
    }
    com_ptr<IMFMediaEngineClassFactory> f;
    if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(f.put())))) { g_err = "Windows' video player isn't available"; return false; }
    com_ptr<IMFAttributes> a;
    MFCreateAttributes(a.put(), 3);
    g_notify = new Notify();
    a->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, static_cast<IMFMediaEngineNotify*>(g_notify));
    a->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, g_mgr.get());
    a->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    if (FAILED(f->CreateInstance(0, a.get(), g_eng.put()))) { g_eng = nullptr; g_err = "Couldn't start the video player"; return false; }
    BSTR url = SysAllocString(clip.wstring().c_str());
    HRESULT hr = g_eng->SetSource(url);
    SysFreeString(url);
    if (FAILED(hr)) { g_err = "Couldn't open the clip"; Close(); return false; }
    g_eng->SetLoop(FALSE);
    g_eng->Load();
    util::Log("clipedit: opened %s", util::Narrow(clip.filename().wstring()).c_str());
    return true;
}

bool IsOpen() { return g_eng != nullptr || !g_err.empty(); }
fs::path Path() { return g_path; }
std::string Error() {
    if (g_notify && g_notify->failed) return "This clip can't be played";
    return g_err;
}
bool Ready() { return g_eng && g_notify && g_notify->loaded; }
double Duration() { if (!Ready()) return 0; double d = g_eng->GetDuration(); return std::isfinite(d) ? d : 0; }
double Time() { return g_eng ? g_eng->GetCurrentTime() : 0; }
bool Playing() { return g_eng && !g_eng->IsPaused() && !g_eng->IsEnded(); }
void Play() {
    if (!g_eng) return;
    if (g_eng->IsEnded()) g_eng->SetCurrentTime(0);
    g_eng->Play();
}
void Pause() { if (g_eng) g_eng->Pause(); }
void Seek(double s) { if (g_eng) g_eng->SetCurrentTime(std::clamp(s, 0.0, std::max(0.0, Duration()))); }
void SetMuted(bool m) { if (g_eng) g_eng->SetMuted(m); }
bool Muted() { return g_eng && g_eng->GetMuted(); }

ID3D11ShaderResourceView* Frame(int& w, int& h) {
    w = g_tw; h = g_th;
    if (!Ready()) return nullptr;
    DWORD vw = 0, vh = 0;
    if (FAILED(g_eng->GetNativeVideoSize(&vw, &vh)) || !vw || !vh) return g_haveFrame ? g_srv.get() : nullptr;
    if (!g_tex || (int)vw != g_tw || (int)vh != g_th) {
        g_srv = nullptr; g_tex = nullptr;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = vw; d.Height = vh; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(app::Device()->CreateTexture2D(&d, nullptr, g_tex.put()))) return nullptr;
        app::Device()->CreateShaderResourceView(g_tex.get(), nullptr, g_srv.put());
        g_tw = vw; g_th = vh; g_haveFrame = false;
    }
    LONGLONG pts;
    if (g_eng->OnVideoStreamTick(&pts) == S_OK) {
        RECT dst{ 0, 0, (LONG)vw, (LONG)vh };
        MFARGB black{ 0, 0, 0, 255 };
        if (SUCCEEDED(g_eng->TransferVideoFrame(g_tex.get(), nullptr, &dst, &black))) g_haveFrame = true;
    }
    w = g_tw; h = g_th;
    return g_haveFrame ? g_srv.get() : nullptr;
}

// ------------------------------------------------------------------ export
static std::mutex g_exMx;
static ExportState g_ex;
static std::thread g_exThread;

ExportState GetExport() { std::lock_guard lk(g_exMx); return g_ex; }
void ClearExport() { std::lock_guard lk(g_exMx); if (!g_ex.busy) g_ex = {}; }

static fs::path FreeName(const fs::path& clip, const std::wstring& tag) {
    fs::path dir = clip.parent_path();
    std::wstring stem = clip.stem().wstring();
    for (int i = 1; i < 1000; ++i) {
        fs::path p = dir / (stem + L" " + tag + (i > 1 ? L" " + std::to_wstring(i) : L"") + L".mp4");
        if (!fs::exists(p)) return p;
    }
    return dir / (stem + L" " + tag + L".mp4");
}

static int Even(double v) { int x = (int)std::lround(v); return std::max(2, x - (x & 1)); }

// One pass: decode [in, out], scale to w x h, encode at vbr bits/s. Empty string = success.
static std::string Transcode(const fs::path& src, const fs::path& dst, double in, double out,
                             int w, int h, UINT32 fps, UINT32 vbr, std::atomic<float>& prog) {
    com_ptr<IMFAttributes> ra;
    MFCreateAttributes(ra.put(), 1);
    ra->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);   // colour convert + resize
    com_ptr<IMFSourceReader> rd;
    if (FAILED(MFCreateSourceReaderFromURL(src.c_str(), ra.get(), rd.put()))) return "Couldn't read the clip";

    // video out of the reader: NV12 at the size we want
    com_ptr<IMFMediaType> vt;
    MFCreateMediaType(vt.put());
    vt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    vt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    MFSetAttributeSize(vt.get(), MF_MT_FRAME_SIZE, w, h);
    MFSetAttributeRatio(vt.get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(vt.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    vt->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (FAILED(rd->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, vt.get()))) return "Couldn't decode the video";

    // audio: 16-bit PCM in, AAC out (if the clip has sound)
    bool audio = false;
    com_ptr<IMFMediaType> nat;
    UINT32 rate = 48000, ch = 2;
    if (SUCCEEDED(rd->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nat.put()))) {
        nat->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        nat->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        com_ptr<IMFMediaType> at;
        MFCreateMediaType(at.put());
        at->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        at->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        at->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        at->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        at->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, ch);
        audio = (rate == 44100 || rate == 48000) && ch >= 1 && ch <= 2 &&
                SUCCEEDED(rd->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, at.get()));
    }
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    if (audio) rd->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

    com_ptr<IMFAttributes> wa;
    MFCreateAttributes(wa.put(), 2);
    wa->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    wa->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    com_ptr<IMFSinkWriter> wr;
    if (FAILED(MFCreateSinkWriterFromURL(dst.c_str(), nullptr, wa.get(), wr.put()))) return "Couldn't create the new file";

    com_ptr<IMFMediaType> vo;
    MFCreateMediaType(vo.put());
    vo->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    vo->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    vo->SetUINT32(MF_MT_AVG_BITRATE, vbr);
    MFSetAttributeSize(vo.get(), MF_MT_FRAME_SIZE, w, h);
    MFSetAttributeRatio(vo.get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(vo.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    vo->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    vo->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    DWORD vIdx = 0, aIdx = 0;
    if (FAILED(wr->AddStream(vo.get(), &vIdx))) return "No H.264 encoder";
    com_ptr<IMFMediaType> vin;
    rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, vin.put());
    if (FAILED(wr->SetInputMediaType(vIdx, vin.get(), nullptr))) return "The encoder refused the video";
    if (audio) {
        com_ptr<IMFMediaType> ao;
        MFCreateMediaType(ao.put());
        ao->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        ao->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, ch);
        ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);   // 128 kbit/s
        com_ptr<IMFMediaType> ain;
        rd->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, ain.put());
        if (FAILED(wr->AddStream(ao.get(), &aIdx)) || FAILED(wr->SetInputMediaType(aIdx, ain.get(), nullptr))) return "The encoder refused the sound";
    }

    PROPVARIANT pv; PropVariantInit(&pv);
    pv.vt = VT_I8; pv.hVal.QuadPart = (LONGLONG)(in * 1e7);
    rd->SetCurrentPosition(GUID_NULL, pv);
    if (FAILED(wr->BeginWriting())) return "Couldn't start writing";

    const LONGLONG t0 = (LONGLONG)(in * 1e7), t1 = (LONGLONG)(out * 1e7);
    bool vDone = false, aDone = !audio;
    LONGLONG lastV = 0, lastA = 0;
    while (!vDone || !aDone) {
        DWORD stream = 0, flags = 0; LONGLONG ts = 0;
        com_ptr<IMFSample> s;
        DWORD which = !vDone ? (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM : (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
        // keep the two streams roughly side by side: read whichever is behind
        if (!vDone && !aDone) which = lastA < lastV ? (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM : (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
        if (FAILED(rd->ReadSample(which, 0, &stream, &flags, &ts, s.put()))) { wr->Finalize(); return "Reading the clip failed"; }
        bool isV = which == (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { (isV ? vDone : aDone) = true; continue; }
        if (!s) continue;
        (isV ? lastV : lastA) = ts;
        if (ts >= t1) { (isV ? vDone : aDone) = true; continue; }
        if (ts < t0) continue;
        s->DeleteAllItems();   // drop what the decoder carried over (its own decode timestamps would stretch the file to the old times)
        s->SetSampleTime(ts - t0);
        if (FAILED(wr->WriteSample(isV ? vIdx : aIdx, s.get()))) { wr->Finalize(); return "Writing the new clip failed"; }
        if (isV) prog = (float)std::clamp((double)(ts - t0) / std::max<LONGLONG>(1, t1 - t0), 0.0, 1.0);
    }
    if (FAILED(wr->Finalize())) return "Couldn't finish the new clip";
    return {};
}

static void ExportThread(fs::path src, double in, double out, bool discord) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    MFStartup(MF_VERSION);
    auto set = [](auto fn) { std::lock_guard lk(g_exMx); fn(g_ex); };
    std::atomic<float> prog{0};
    std::atomic<bool> running{true};
    std::thread ticker([&] { while (running) { set([&](ExportState& e) { e.progress = prog; }); Sleep(100); } });

    std::string err;
    fs::path dst;
    do {
        // what the clip is: size, frame rate, overall bitrate
        com_ptr<IMFSourceReader> rd;
        if (FAILED(MFCreateSourceReaderFromURL(src.c_str(), nullptr, rd.put()))) { err = "Couldn't read the clip"; break; }
        com_ptr<IMFMediaType> nt;
        if (FAILED(rd->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nt.put()))) { err = "The clip has no video"; break; }
        UINT32 sw = 0, sh = 0, fn = 60, fd = 1;
        MFGetAttributeSize(nt.get(), MF_MT_FRAME_SIZE, &sw, &sh);
        MFGetAttributeRatio(nt.get(), MF_MT_FRAME_RATE, &fn, &fd);
        UINT32 fps = fd ? std::clamp<UINT32>((fn + fd / 2) / fd, 15, 120) : 60;
        PROPVARIANT dur; PropVariantInit(&dur);
        double total = 0;
        if (SUCCEEDED(rd->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &dur))) total = dur.uhVal.QuadPart / 1e7;
        PropVariantClear(&dur);
        rd = nullptr;
        if (!sw || !sh) { err = "The clip has no video"; break; }
        double len = std::max(0.5, out - in);

        if (!discord) {
            // the clip's own quality: same size and frame rate, same bitrate as the original
            std::error_code ec;
            double bytes = (double)fs::file_size(src, ec);
            UINT32 vbr = total > 0 && bytes > 0 ? (UINT32)std::clamp(bytes * 8 / total * 1.05, 2e6, 60e6) : 16000000;
            dst = FreeName(src, L"trimmed");
            err = Transcode(src, dst, in, out, (int)sw, (int)sh, fps, vbr, prog);
            break;
        }
        // Discord: aim for 9 MB (the limit is 10), smaller picture / 30 FPS when the bitrate is tight
        const double target = 9.0 * 1000 * 1000 * 8;
        double vbr = (target / len - 128000) * 0.93;
        for (int attempt = 0; attempt < 2; ++attempt) {
            vbr = std::max(250000.0, vbr);
            int outH = (int)sh;
            UINT32 f = fps;
            if (vbr < 2.2e6) outH = std::min<int>(outH, 720);
            if (vbr < 1.2e6) { outH = std::min<int>(outH, 480); f = std::min<UINT32>(f, 30); }
            else if (vbr < 2.2e6) f = std::min<UINT32>(f, 30);
            if (outH > 1080) outH = 1080;
            int outW = Even((double)sw * outH / sh);
            outH = Even(outH);
            if (dst.empty()) dst = FreeName(src, L"discord");
            prog = 0;
            err = Transcode(src, dst, in, out, outW, outH, f, (UINT32)vbr, prog);
            if (!err.empty()) break;
            std::error_code ec;
            uintmax_t got = fs::file_size(dst, ec);
            util::Log("clipedit: discord export %dx%d@%u %.0f kbit/s -> %.2f MB", outW, outH, f, vbr / 1000, got / 1e6);
            if (got < 9.8 * 1000 * 1000) break;
            vbr *= 9.0e6 / (double)got * 0.9;   // came out too big: once more, smaller
        }
    } while (false);

    running = false;
    ticker.join();
    if (!err.empty()) { std::error_code ec; if (!dst.empty()) fs::remove(dst, ec); }
    util::Log("clipedit: export %s", err.empty() ? util::Narrow(dst.filename().wstring()).c_str() : err.c_str());
    set([&](ExportState& e) { e.busy = false; e.progress = 1; e.error = err; e.out = err.empty() ? dst : fs::path(); });
    MFShutdown();
}

void Export(double in, double out, bool discord) {
    {
        std::lock_guard lk(g_exMx);
        if (g_ex.busy || g_path.empty()) return;
        g_ex = {}; g_ex.busy = true;
    }
    if (g_exThread.joinable()) g_exThread.join();
    g_exThread = std::thread(ExportThread, g_path, in, out, discord);
}

bool CopyToClipboard(const fs::path& p) {
    std::wstring s = p.wstring();
    size_t bytes = sizeof(DROPFILES) + (s.size() + 2) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GHND, bytes);
    if (!mem) return false;
    auto* df = (DROPFILES*)GlobalLock(mem);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    memcpy((BYTE*)df + sizeof(DROPFILES), s.c_str(), s.size() * sizeof(wchar_t));   // + the double null from GHND
    GlobalUnlock(mem);
    if (!OpenClipboard(app::g_hwnd)) { GlobalFree(mem); return false; }
    EmptyClipboard();
    bool ok = SetClipboardData(CF_HDROP, mem) != nullptr;
    CloseClipboard();
    if (!ok) GlobalFree(mem);
    return ok;
}

}

namespace clipedit {
// --clip-export <mp4> <in> <out> <discord 0/1>: the same export, run here and waited for (log has the result)
void TestExport(const fs::path& src, double in, double out, bool discord) {
    { std::lock_guard lk(g_exMx); g_ex = {}; g_ex.busy = true; }
    std::thread(ExportThread, src, in, out, discord).join();
    auto e = GetExport();
    util::Log("clip-export test: %s", e.error.empty() ? util::Narrow(e.out.wstring()).c_str() : e.error.c_str());
}
}
