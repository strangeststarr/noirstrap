// Instant replay: Windows Graphics Capture (one window) -> D3D11 video processor (BGRA -> NV12,
// scaled + letterboxed) -> hardware H.264 encoder MFT -> rolling buffer of encoded frames.
// Audio: WASAPI loopback of just the Roblox process (or everything) -> AAC encoder MFT -> buffer.
// Saving muxes the buffered packets into an .mp4 with the Sink Writer (no re-encoding).
#include <unknwn.h>
#include "Replay.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Games.h"
#include "AntiAfk.h"
#include "Card.h"
#include "Lang.h"
#include "Util.h"
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mftransform.h>
#include <codecapi.h>
#include <icodecapi.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <shlobj.h>
#include <shellapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cmath>
#include <ctime>

#pragma comment(lib, "mfplat")
#pragma comment(lib, "mfuuid")
#pragma comment(lib, "mfreadwrite")
#pragma comment(lib, "mmdevapi")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "windowsapp")

using winrt::com_ptr;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace wdx = winrt::Windows::Graphics::DirectX;

namespace replay {

// ------------------------------------------------------------------ shared state
struct Pkt { int64_t t = 0, d = 0; bool key = false; std::shared_ptr<std::vector<uint8_t>> data; };

static std::mutex g_bufMx;
static std::deque<Pkt> g_vid, g_aud;
static com_ptr<IMFMediaType> g_vidType, g_audType;   // what the muxer gets (H.264 + sequence header, AAC)
static int g_outW = 0, g_outH = 0, g_fps = 60;
static int64_t g_keep = 0;                           // 100 ns units

static std::mutex g_stMx;
static std::atomic<int> g_state{(int)State::Off};
static std::string g_status = "Off", g_encoder;
static std::atomic<bool> g_saving{false};

static void SetStatus(State s, const std::string& msg) {
    g_state = (int)s;
    std::lock_guard lk(g_stMx);
    if (g_status != msg) util::Log("replay: %s", msg.c_str());
    g_status = msg;
}

static int64_t Qpc100ns() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (int64_t)((double)c.QuadPart * 1e7 / (double)f.QuadPart);
}

const char* KeyName(int idx) {
    switch (idx) { case 1: return "Alt + V"; case 2: return "Ctrl + Shift + R"; }
    return "Alt + C";
}

std::filesystem::path Folder() {
    std::string f;
    { std::lock_guard lk(config::Mutex()); f = config::Get().replay.folder; }
    if (!f.empty()) return util::Widen(f);
    PWSTR p = nullptr; fs::path r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    if (r.empty()) r = util::AppDir();
    return r / L"Noirstrap";
}

// ------------------------------------------------------------------ recorder (one session)
struct Recorder {
    // settings this session was built for
    int fps = 60, quality = 1, audioMode = 1, seconds = 30;
    HWND target = nullptr; std::atomic<DWORD> pid{0};
    std::atomic<HWND> swapTo{nullptr};      // you went to another client: film that one from now on (same buffer)
    std::mutex capMx;                       // held while the capture source is swapped

    // D3D
    com_ptr<ID3D11Device> dev;
    com_ptr<ID3D11DeviceContext> ctx;
    com_ptr<ID3D11VideoDevice> vdev;
    com_ptr<ID3D11VideoContext> vctx;
    com_ptr<IMFDXGIDeviceManager> mgr;
    UINT mgrToken = 0;
    LUID luid{};

    // capture
    wgc::GraphicsCaptureItem item{ nullptr };
    wgc::Direct3D11CaptureFramePool pool{ nullptr };
    wgc::GraphicsCaptureSession session{ nullptr };
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice rtDev{ nullptr };
    winrt::event_token frameTok{};
    std::mutex texMx;
    com_ptr<ID3D11Texture2D> latest;       // last captured frame (content size)
    int latestW = 0, latestH = 0;
    bool haveFrame = false;
    winrt::Windows::Graphics::SizeInt32 poolSize{};

    // video processor
    com_ptr<ID3D11VideoProcessorEnumerator> vpEnum;
    com_ptr<ID3D11VideoProcessor> vp;
    int vpInW = 0, vpInH = 0;
    std::vector<com_ptr<ID3D11Texture2D>> nv12;
    size_t nv12Next = 0;
    com_ptr<ID3D11Texture2D> staging;       // software encoder path

    // video encoder
    com_ptr<IMFTransform> enc;
    com_ptr<IMFMediaEventGenerator> encEvents;
    bool async = false, hw = false;
    DWORD inId = 0, outId = 0;
    bool providesSamples = false;
    DWORD outBufSize = 0;
    int needInput = 0;
    int outW = 0, outH = 0;

    // audio
    std::thread audioThread;
    std::atomic<bool> audioRun{false};

    std::atomic<bool> run{false};
    std::thread thread;
    int64_t t0 = 0;                         // timeline origin (100 ns QPC)
    std::string error;
};

static std::unique_ptr<Recorder> g_rec;
static std::mutex g_recMx;

// ------------------------------------------------------------------ D3D
static bool CreateDevice(Recorder& r) {
    com_ptr<IDXGIFactory6> f6;
    com_ptr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(f6.put()))))
        f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.put()));
    D3D_FEATURE_LEVEL lv[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(adapter.get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                   lv, 2, D3D11_SDK_VERSION, r.dev.put(), nullptr, r.ctx.put());
    if (FAILED(hr)) { r.error = "Couldn't open the graphics card for recording"; return false; }
    if (adapter) { DXGI_ADAPTER_DESC1 d; adapter->GetDesc1(&d); r.luid = d.AdapterLuid; }
    if (auto mt = r.dev.try_as<ID3D10Multithread>()) mt->SetMultithreadProtected(TRUE);
    r.vdev = r.dev.try_as<ID3D11VideoDevice>();
    r.vctx = r.ctx.try_as<ID3D11VideoContext>();
    if (!r.vdev || !r.vctx) { r.error = "This graphics driver has no video processor"; return false; }
    if (FAILED(MFCreateDXGIDeviceManager(&r.mgrToken, r.mgr.put())) || FAILED(r.mgr->ResetDevice(r.dev.get(), r.mgrToken))) {
        r.error = "Media Foundation couldn't use the graphics card"; return false;
    }
    auto dxgi = r.dev.as<IDXGIDevice>();
    winrt::com_ptr<::IInspectable> insp;
    if (FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), insp.put()))) { r.error = "Capture device failed"; return false; }
    r.rtDev = insp.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
    return true;
}

// ------------------------------------------------------------------ capture
template <class T> static com_ptr<T> SurfaceTexture(const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface& s) {
    auto access = s.as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    com_ptr<T> t;
    access->GetInterface(winrt::guid_of<T>(), t.put_void());
    return t;
}

static void OnFrame(Recorder& r) {
    std::unique_lock cl(r.capMx, std::try_to_lock);   // mid-swap: skip, the swap pulls the next frame itself
    if (!cl || !r.pool) return;
    auto frame = r.pool.TryGetNextFrame();
    if (!frame) return;
    auto cs = frame.ContentSize();
    auto src = SurfaceTexture<ID3D11Texture2D>(frame.Surface());
    if (!src) return;
    D3D11_TEXTURE2D_DESC sd; src->GetDesc(&sd);
    int w = std::min<int>(cs.Width, sd.Width), h = std::min<int>(cs.Height, sd.Height);
    if (w < 16 || h < 16) return;
    {
        std::lock_guard lk(r.texMx);
        if (!r.latest || r.latestW != w || r.latestH != h) {
            D3D11_TEXTURE2D_DESC d{};
            d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            r.latest = nullptr;
            if (FAILED(r.dev->CreateTexture2D(&d, nullptr, r.latest.put()))) return;
            r.latestW = w; r.latestH = h;
        }
        D3D11_BOX box{ 0, 0, 0, (UINT)w, (UINT)h, 1 };
        r.ctx->CopySubresourceRegion(r.latest.get(), 0, 0, 0, 0, src.get(), 0, &box);
        r.haveFrame = true;
    }
    if (cs.Width != r.poolSize.Width || cs.Height != r.poolSize.Height) {
        r.poolSize = cs;
        r.pool.Recreate(r.rtDev, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, cs);
    }
}

static bool StartCapture(Recorder& r, HWND wnd, HMONITOR mon) {
    try {
        auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        HRESULT hr = wnd ? interop->CreateForWindow(wnd, winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(r.item))
                         : interop->CreateForMonitor(mon, winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(r.item));
        if (FAILED(hr) || !r.item) { r.error = "Windows wouldn't let Noirstrap capture that window"; return false; }
        r.poolSize = r.item.Size();
        r.pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(r.rtDev, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, r.poolSize);
        Recorder* rp = &r;
        r.frameTok = r.pool.FrameArrived([rp](auto&&, auto&&) { try { OnFrame(*rp); } catch (...) {} });
        r.session = r.pool.CreateCaptureSession(r.item);
        try { r.session.IsCursorCaptureEnabled(true); } catch (...) {}
        // Windows 11 draws a yellow border around captured windows unless the app may turn it off.
        try {
            using winrt::Windows::Foundation::Metadata::ApiInformation;
            if (ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired")) {
                wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless).get();
                r.session.IsBorderRequired(false);
            }
        } catch (...) {}
        r.session.StartCapture();
        return true;
    } catch (const winrt::hresult_error& e) {
        r.error = "Capture failed: " + winrt::to_string(e.message());
        return false;
    }
}

static void StopCapture(Recorder& r) {
    try {
        if (r.pool) { r.pool.FrameArrived(r.frameTok); }
        if (r.session) r.session.Close();
        if (r.pool) r.pool.Close();
    } catch (...) {}
    r.session = nullptr; r.pool = nullptr; r.item = nullptr;
}

// ------------------------------------------------------------------ BGRA -> NV12 (scaled, letterboxed)
static bool EnsureProcessor(Recorder& r, int inW, int inH) {
    if (r.vp && r.vpInW == inW && r.vpInH == inH) return true;
    r.vp = nullptr; r.vpEnum = nullptr;
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC cd{};
    cd.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    cd.InputWidth = inW; cd.InputHeight = inH;
    cd.OutputWidth = r.outW; cd.OutputHeight = r.outH;
    cd.InputFrameRate = { (UINT)r.fps, 1 }; cd.OutputFrameRate = { (UINT)r.fps, 1 };
    cd.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
    if (FAILED(r.vdev->CreateVideoProcessorEnumerator(&cd, r.vpEnum.put()))) return false;
    if (FAILED(r.vdev->CreateVideoProcessor(r.vpEnum.get(), 0, r.vp.put()))) return false;
    r.vpInW = inW; r.vpInH = inH;

    D3D11_VIDEO_PROCESSOR_COLOR_SPACE in{}; in.RGB_Range = 0;                     // full-range RGB
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE out{}; out.YCbCr_Matrix = 1; out.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    r.vctx->VideoProcessorSetStreamColorSpace(r.vp.get(), 0, &in);
    r.vctx->VideoProcessorSetOutputColorSpace(r.vp.get(), &out);
    D3D11_VIDEO_COLOR black{}; black.YCbCr = { 16.f / 255, 0.5f, 0.5f, 1.f };
    r.vctx->VideoProcessorSetOutputBackgroundColor(r.vp.get(), TRUE, &black);
    r.vctx->VideoProcessorSetStreamAutoProcessingMode(r.vp.get(), 0, FALSE);
    // keep the aspect ratio: fit inside the output, bars on the sides / top
    float s = std::min((float)r.outW / inW, (float)r.outH / inH);
    int w = ((int)(inW * s)) & ~1, h = ((int)(inH * s)) & ~1;
    RECT dst{ (r.outW - w) / 2, (r.outH - h) / 2, (r.outW - w) / 2 + w, (r.outH - h) / 2 + h };
    RECT src{ 0, 0, inW, inH };
    r.vctx->VideoProcessorSetStreamSourceRect(r.vp.get(), 0, TRUE, &src);
    r.vctx->VideoProcessorSetStreamDestRect(r.vp.get(), 0, TRUE, &dst);
    RECT full{ 0, 0, r.outW, r.outH };
    r.vctx->VideoProcessorSetOutputTargetRect(r.vp.get(), TRUE, &full);
    return true;
}

static com_ptr<ID3D11Texture2D> Convert(Recorder& r) {
    std::lock_guard lk(r.texMx);
    if (!r.haveFrame || !r.latest) return nullptr;
    if (!EnsureProcessor(r, r.latestW, r.latestH)) return nullptr;
    if (r.nv12.empty()) {
        for (int i = 0; i < 12; ++i) {
            D3D11_TEXTURE2D_DESC d{};
            d.Width = r.outW; d.Height = r.outH; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_NV12;
            d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET;
            com_ptr<ID3D11Texture2D> t;
            if (FAILED(r.dev->CreateTexture2D(&d, nullptr, t.put()))) return nullptr;
            r.nv12.push_back(t);
        }
    }
    auto& outTex = r.nv12[r.nv12Next++ % r.nv12.size()];
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd{}; ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd{}; ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    com_ptr<ID3D11VideoProcessorInputView> iv;
    com_ptr<ID3D11VideoProcessorOutputView> ov;
    if (FAILED(r.vdev->CreateVideoProcessorInputView(r.latest.get(), r.vpEnum.get(), &ivd, iv.put()))) return nullptr;
    if (FAILED(r.vdev->CreateVideoProcessorOutputView(outTex.get(), r.vpEnum.get(), &ovd, ov.put()))) return nullptr;
    D3D11_VIDEO_PROCESSOR_STREAM st{}; st.Enable = TRUE; st.pInputSurface = iv.get();
    if (FAILED(r.vctx->VideoProcessorBlt(r.vp.get(), ov.get(), 0, 1, &st))) return nullptr;
    return outTex;
}

// ------------------------------------------------------------------ H.264 encoder
static int Bitrate(int w, int h, int fps) {
    double px = (double)w * h * fps;
    return (int)std::clamp(px * 0.12, 4.0e6, 40.0e6);    // ~15 Mbps at 1080p60
}

static bool SetupEncoder(Recorder& r) {
    MFT_REGISTER_TYPE_INFO in{ MFMediaType_Video, MFVideoFormat_NV12 }, out{ MFMediaType_Video, MFVideoFormat_H264 };
    IMFActivate** acts = nullptr; UINT32 n = 0;
    MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER, &in, &out, &acts, &n);
    int pick = -1;
    for (UINT32 i = 0; i < n; ++i) {
        UINT64 l = 0;
        if (SUCCEEDED(acts[i]->GetUINT64(MFT_ENUM_ADAPTER_LUID, &l)) && l == (((UINT64)(UINT32)r.luid.HighPart << 32) | r.luid.LowPart)) { pick = i; break; }
    }
    if (pick < 0 && n) pick = 0;
    if (pick >= 0) {
        wchar_t* name = nullptr; UINT32 len = 0;
        if (SUCCEEDED(acts[pick]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &len))) {
            std::lock_guard lk(g_stMx); g_encoder = util::Narrow(name); CoTaskMemFree(name);
        }
        acts[pick]->ActivateObject(IID_PPV_ARGS(r.enc.put()));
        r.hw = true;
    }
    for (UINT32 i = 0; i < n; ++i) acts[i]->Release();
    CoTaskMemFree(acts);
    if (!r.enc) {   // no hardware encoder: Windows' own software one (higher CPU use)
        acts = nullptr; n = 0;
        MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in, &out, &acts, &n);
        if (n) { acts[0]->ActivateObject(IID_PPV_ARGS(r.enc.put())); std::lock_guard lk(g_stMx); g_encoder = "Windows software H.264 encoder"; }
        for (UINT32 i = 0; i < n; ++i) acts[i]->Release();
        CoTaskMemFree(acts);
        r.hw = false;
    }
    if (!r.enc) { r.error = "No H.264 encoder found on this PC"; return false; }

    com_ptr<IMFAttributes> attrs;
    if (SUCCEEDED(r.enc->GetAttributes(attrs.put())) && attrs) {
        UINT32 isAsync = 0;
        if (SUCCEEDED(attrs->GetUINT32(MF_TRANSFORM_ASYNC, &isAsync)) && isAsync) {
            attrs->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
            r.async = true;
        }
        attrs->SetUINT32(MF_LOW_LATENCY, FALSE);
    }
    if (r.hw) {
        if (FAILED(r.enc->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)r.mgr.get()))) {
            r.error = "The hardware encoder refused the graphics device"; return false;
        }
    }
    DWORD ic = 0, oc = 0;
    if (SUCCEEDED(r.enc->GetStreamCount(&ic, &oc))) {
        DWORD ids[2] = {};
        if (r.enc->GetStreamIDs(1, &ids[0], 1, &ids[1]) == S_OK) { r.inId = ids[0]; r.outId = ids[1]; }
    }

    if (auto api = r.enc.try_as<ICodecAPI>()) {
        VARIANT v; VariantInit(&v);
        v.vt = VT_UI4; v.ulVal = eAVEncCommonRateControlMode_UnconstrainedVBR; api->SetValue(&CODECAPI_AVEncCommonRateControlMode, &v);
        v.vt = VT_UI4; v.ulVal = (ULONG)Bitrate(r.outW, r.outH, r.fps); api->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &v);
        v.vt = VT_UI4; v.ulVal = (ULONG)r.fps; api->SetValue(&CODECAPI_AVEncMPVGOPSize, &v);         // a keyframe every second
        v.vt = VT_UI4; v.ulVal = 0; api->SetValue(&CODECAPI_AVEncMPVDefaultBPictureCount, &v);   // no B-frames: simple muxing
    }

    com_ptr<IMFMediaType> ot;
    MFCreateMediaType(ot.put());
    ot->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    ot->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    ot->SetUINT32(MF_MT_AVG_BITRATE, Bitrate(r.outW, r.outH, r.fps));
    MFSetAttributeSize(ot.get(), MF_MT_FRAME_SIZE, r.outW, r.outH);
    MFSetAttributeRatio(ot.get(), MF_MT_FRAME_RATE, r.fps, 1);
    MFSetAttributeRatio(ot.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    ot->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    ot->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    ot->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    ot->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    HRESULT hr = r.enc->SetOutputType(r.outId, ot.get(), 0);
    if (FAILED(hr)) { r.error = "The encoder refused " + std::to_string(r.outW) + "x" + std::to_string(r.outH); return false; }

    com_ptr<IMFMediaType> it;
    for (DWORD i = 0;; ++i) {
        com_ptr<IMFMediaType> t;
        if (FAILED(r.enc->GetInputAvailableType(r.inId, i, t.put()))) break;
        GUID sub; t->GetGUID(MF_MT_SUBTYPE, &sub);
        if (sub == MFVideoFormat_NV12) { it = t; break; }
    }
    if (!it) { MFCreateMediaType(it.put()); it->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); it->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); }
    MFSetAttributeSize(it.get(), MF_MT_FRAME_SIZE, r.outW, r.outH);
    MFSetAttributeRatio(it.get(), MF_MT_FRAME_RATE, r.fps, 1);
    MFSetAttributeRatio(it.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    it->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (FAILED(r.enc->SetInputType(r.inId, it.get(), 0))) { r.error = "The encoder refused NV12 input"; return false; }

    MFT_OUTPUT_STREAM_INFO si{};
    r.enc->GetOutputStreamInfo(r.outId, &si);
    r.providesSamples = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    r.outBufSize = std::max<DWORD>(si.cbSize, r.outW * r.outH * 2);

    if (r.async) r.encEvents = r.enc.try_as<IMFMediaEventGenerator>();
    r.enc->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    r.enc->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

    // muxer type (the sequence header is added once the encoder produced it)
    com_ptr<IMFMediaType> mux;
    MFCreateMediaType(mux.put());
    ot->CopyAllItems(mux.get());
    std::lock_guard lk(g_bufMx);
    g_vidType = mux;
    return true;
}

// SPS + PPS from an Annex-B keyframe, if the encoder didn't put them on its output type.
static std::vector<uint8_t> SeqHeaderFrom(const uint8_t* p, size_t n) {
    std::vector<uint8_t> out;
    size_t i = 0;
    auto startAt = [&](size_t k) { return k + 3 < n && p[k] == 0 && p[k + 1] == 0 && (p[k + 2] == 1 || (p[k + 2] == 0 && p[k + 3] == 1)); };
    while (i < n) {
        if (!startAt(i)) { ++i; continue; }
        size_t sc = p[i + 2] == 1 ? 3 : 4, s = i + sc, e = s;
        while (e < n && !startAt(e)) ++e;
        int type = s < n ? (p[s] & 0x1f) : 0;
        if (type == 7 || type == 8) { const uint8_t hdr[4] = { 0, 0, 0, 1 }; out.insert(out.end(), hdr, hdr + 4); out.insert(out.end(), p + s, p + e); }
        i = e;
    }
    return out;
}

static void StoreVideo(Recorder& r, IMFSample* s) {
    LONGLONG t = 0, d = 0;
    s->GetSampleTime(&t); s->GetSampleDuration(&d);
    if (!d) d = 10000000LL / r.fps;
    UINT32 key = 0; s->GetUINT32(MFSampleExtension_CleanPoint, &key);
    com_ptr<IMFMediaBuffer> b;
    if (FAILED(s->ConvertToContiguousBuffer(b.put()))) return;
    BYTE* p = nullptr; DWORD len = 0;
    if (FAILED(b->Lock(&p, nullptr, &len))) return;
    auto data = std::make_shared<std::vector<uint8_t>>(p, p + len);
    b->Unlock();

    std::lock_guard lk(g_bufMx);
    if (g_vidType) {
        UINT32 sz = 0;
        if (FAILED(g_vidType->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &sz)) || !sz) {
            com_ptr<IMFMediaType> cur;
            UINT8* blob = nullptr; UINT32 bl = 0;
            if (SUCCEEDED(r.enc->GetOutputCurrentType(r.outId, cur.put())) && SUCCEEDED(cur->GetAllocatedBlob(MF_MT_MPEG_SEQUENCE_HEADER, &blob, &bl)) && bl) {
                g_vidType->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER, blob, bl);
                CoTaskMemFree(blob);
            } else if (key) {
                auto h = SeqHeaderFrom(data->data(), data->size());
                if (!h.empty()) g_vidType->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER, h.data(), (UINT32)h.size());
            }
        }
    }
    g_vid.push_back({ t, d, key != 0, data });
    int64_t newest = t;
    while (!g_vid.empty() && newest - g_vid.front().t > g_keep + 30000000LL) g_vid.pop_front();
}

static void DrainOutput(Recorder& r) {
    for (;;) {
        MFT_OUTPUT_DATA_BUFFER ob{}; ob.dwStreamID = r.outId;
        com_ptr<IMFSample> mine;
        if (!r.providesSamples) {
            com_ptr<IMFMediaBuffer> mb;
            MFCreateSample(mine.put());
            MFCreateMemoryBuffer(r.outBufSize, mb.put());
            mine->AddBuffer(mb.get());
            ob.pSample = mine.get();
        }
        DWORD status = 0;
        HRESULT hr = r.enc->ProcessOutput(0, 1, &ob, &status);
        if (ob.pEvents) ob.pEvents->Release();
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return;
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            com_ptr<IMFMediaType> t;
            if (SUCCEEDED(r.enc->GetOutputAvailableType(r.outId, 0, t.put()))) r.enc->SetOutputType(r.outId, t.get(), 0);
            continue;
        }
        if (FAILED(hr)) return;
        if (ob.pSample) {
            StoreVideo(r, ob.pSample);
            if (r.providesSamples) ob.pSample->Release();
        }
        if (r.async) return;   // async MFTs announce each output with an event
    }
}

static void FeedFrame(Recorder& r, int64_t t) {
    auto tex = Convert(r);
    if (!tex) return;
    com_ptr<IMFSample> s;
    com_ptr<IMFMediaBuffer> b;
    MFCreateSample(s.put());
    if (r.hw) {
        if (FAILED(MFCreateDXGISurfaceBuffer(__uuidof(ID3D11Texture2D), tex.get(), 0, FALSE, b.put()))) return;
        if (auto b2 = b.try_as<IMF2DBuffer>()) { DWORD len = 0; b2->GetContiguousLength(&len); b->SetCurrentLength(len); }
    } else {
        // software encoder: copy the NV12 frame back to system memory
        if (!r.staging) {
            D3D11_TEXTURE2D_DESC d{}; tex->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(r.dev->CreateTexture2D(&d, nullptr, r.staging.put()))) return;
        }
        r.ctx->CopyResource(r.staging.get(), tex.get());
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(r.ctx->Map(r.staging.get(), 0, D3D11_MAP_READ, 0, &m))) return;
        DWORD size = r.outW * r.outH * 3 / 2;
        MFCreateMemoryBuffer(size, b.put());
        BYTE* dst = nullptr; b->Lock(&dst, nullptr, nullptr);
        for (int y = 0; y < r.outH; ++y) memcpy(dst + y * r.outW, (BYTE*)m.pData + y * m.RowPitch, r.outW);
        BYTE* uvSrc = (BYTE*)m.pData + m.RowPitch * r.outH;
        for (int y = 0; y < r.outH / 2; ++y) memcpy(dst + r.outW * r.outH + y * r.outW, uvSrc + y * m.RowPitch, r.outW);
        b->Unlock(); b->SetCurrentLength(size);
        r.ctx->Unmap(r.staging.get(), 0);
    }
    s->AddBuffer(b.get());
    s->SetSampleTime(t);
    s->SetSampleDuration(10000000LL / r.fps);
    HRESULT hr = r.enc->ProcessInput(r.inId, s.get(), 0);
    if (!r.async && SUCCEEDED(hr)) DrainOutput(r);
}

// ------------------------------------------------------------------ audio
struct ActivateHandler : winrt::implements<ActivateHandler, IActivateAudioInterfaceCompletionHandler> {   // agile: required by process loopback
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HRESULT hr = E_FAIL;
    com_ptr<IAudioClient> client;
    ~ActivateHandler() { CloseHandle(done); }
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        HRESULT ahr = E_FAIL; com_ptr<::IUnknown> u;
        hr = op->GetActivateResult(&ahr, u.put());
        if (SUCCEEDED(hr)) hr = ahr;
        if (SUCCEEDED(hr) && u) client = u.as<IAudioClient>();
        SetEvent(done);
        return S_OK;
    }
};

static com_ptr<IAudioClient> OpenLoopback(DWORD pid, int mode) {
    WAVEFORMATEX wf{}; wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = 48000; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4; wf.nAvgBytesPerSec = 48000 * 4;
    com_ptr<IAudioClient> c;
    if (mode == 1 && pid) {   // just Roblox (and anything it starts)
        AUDIOCLIENT_ACTIVATION_PARAMS p{};
        p.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        p.ProcessLoopbackParams.TargetProcessId = pid;
        p.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT pv{}; pv.vt = VT_BLOB; pv.blob.cbSize = sizeof p; pv.blob.pBlobData = (BYTE*)&p;
        auto h = winrt::make_self<ActivateHandler>();
        com_ptr<IActivateAudioInterfaceAsyncOperation> op;
        if (SUCCEEDED(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, h.get(), op.put())) &&
            WaitForSingleObject(h->done, 3000) == WAIT_OBJECT_0 && SUCCEEDED(h->hr))
            c = h->client;
        if (c && FAILED(c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, &wf, nullptr))) c = nullptr;
        return c;
    }
    // everything you hear: loopback of the default output device
    com_ptr<IMMDeviceEnumerator> en; com_ptr<IMMDevice> d;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(en.put())))) return nullptr;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, d.put()))) return nullptr;
    if (FAILED(d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, c.put_void()))) return nullptr;
    if (FAILED(c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                             2000000, 0, &wf, nullptr))) return nullptr;
    return c;
}

static com_ptr<IMFTransform> MakeAac() {
    MFT_REGISTER_TYPE_INFO in{ MFMediaType_Audio, MFAudioFormat_PCM }, out{ MFMediaType_Audio, MFAudioFormat_AAC };
    IMFActivate** acts = nullptr; UINT32 n = 0;
    MFTEnumEx(MFT_CATEGORY_AUDIO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in, &out, &acts, &n);
    com_ptr<IMFTransform> t;
    if (n) acts[0]->ActivateObject(IID_PPV_ARGS(t.put()));
    for (UINT32 i = 0; i < n; ++i) acts[i]->Release();
    CoTaskMemFree(acts);
    if (!t) return nullptr;
    com_ptr<IMFMediaType> it, ot;
    MFCreateMediaType(it.put());
    it->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); it->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    it->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); it->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    it->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); it->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    it->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 192000);
    MFCreateMediaType(ot.put());
    ot->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); ot->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    ot->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); ot->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    ot->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); ot->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);   // 192 kbps
    if (FAILED(t->SetInputType(0, it.get(), 0)) || FAILED(t->SetOutputType(0, ot.get(), 0))) {
        if (FAILED(t->SetOutputType(0, ot.get(), 0)) || FAILED(t->SetInputType(0, it.get(), 0))) return nullptr;
    }
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    com_ptr<IMFMediaType> cur;
    if (SUCCEEDED(t->GetOutputCurrentType(0, cur.put()))) {
        com_ptr<IMFMediaType> mux; MFCreateMediaType(mux.put()); cur->CopyAllItems(mux.get());
        std::lock_guard lk(g_bufMx); g_audType = mux;
    }
    return t;
}

static void AacDrain(IMFTransform* aac) {
    MFT_OUTPUT_STREAM_INFO si{}; aac->GetOutputStreamInfo(0, &si);
    for (;;) {
        com_ptr<IMFSample> s; com_ptr<IMFMediaBuffer> b;
        MFCreateSample(s.put()); MFCreateMemoryBuffer(std::max<DWORD>(si.cbSize, 8192), b.put()); s->AddBuffer(b.get());
        MFT_OUTPUT_DATA_BUFFER ob{}; ob.pSample = s.get();
        DWORD st = 0;
        if (aac->ProcessOutput(0, 1, &ob, &st) != S_OK) { if (ob.pEvents) ob.pEvents->Release(); return; }
        if (ob.pEvents) ob.pEvents->Release();
        LONGLONG t = 0, d = 0; s->GetSampleTime(&t); s->GetSampleDuration(&d);
        BYTE* p = nullptr; DWORD len = 0;
        com_ptr<IMFMediaBuffer> cb; s->ConvertToContiguousBuffer(cb.put());
        if (FAILED(cb->Lock(&p, nullptr, &len))) continue;
        auto data = std::make_shared<std::vector<uint8_t>>(p, p + len);
        cb->Unlock();
        std::lock_guard lk(g_bufMx);
        g_aud.push_back({ t, d ? d : 213333, true, data });
        while (!g_aud.empty() && t - g_aud.front().t > g_keep + 30000000LL) g_aud.pop_front();
    }
}

static void AudioLoop(Recorder* r) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    auto aac = MakeAac();
    if (!aac) { util::Log("replay: no AAC encoder, clips will be silent"); return; }
    const int RATE = 48000, CHUNK = 1024;
    std::vector<int16_t> pending;              // interleaved stereo, not yet encoded
    int64_t fed = 0;                           // frames given to the encoder (timeline position)
    // timeline position in frames for "now"
    auto nowFrames = [&] { return (Qpc100ns() - r->t0) * RATE / 10000000LL; };
    fed = std::max<int64_t>(0, nowFrames());
    com_ptr<IAudioClient> client; com_ptr<IAudioCaptureClient> cap;
    DWORD curPid = 0; int64_t nextOpen = 0;

    auto feed = [&](bool flushAll) {
        while ((int64_t)pending.size() >= CHUNK * 2) {
            com_ptr<IMFSample> s; com_ptr<IMFMediaBuffer> b;
            MFCreateSample(s.put()); MFCreateMemoryBuffer(CHUNK * 4, b.put());
            BYTE* d = nullptr; b->Lock(&d, nullptr, nullptr); memcpy(d, pending.data(), CHUNK * 4); b->Unlock(); b->SetCurrentLength(CHUNK * 4);
            s->AddBuffer(b.get());
            s->SetSampleTime(fed * 10000000LL / RATE); s->SetSampleDuration((LONGLONG)CHUNK * 10000000LL / RATE);
            aac->ProcessInput(0, s.get(), 0);
            AacDrain(aac.get());
            pending.erase(pending.begin(), pending.begin() + CHUNK * 2);
            fed += CHUNK;
        }
        (void)flushAll;
    };

    while (r->audioRun) {
        DWORD wantPid = r->pid;
        if ((!client || wantPid != curPid) && Qpc100ns() >= nextOpen) {
            if (client) client->Stop();
            client = nullptr; cap = nullptr;
            client = OpenLoopback(wantPid, r->audioMode);
            if (client && SUCCEEDED(client->GetService(IID_PPV_ARGS(cap.put()))) && SUCCEEDED(client->Start())) curPid = wantPid;
            else { client = nullptr; cap = nullptr; nextOpen = Qpc100ns() + 30000000LL; }
        }
        int64_t have = fed + (int64_t)pending.size() / 2;
        if (cap) {
            UINT32 next = 0;
            while (SUCCEEDED(cap->GetNextPacketSize(&next)) && next) {
                BYTE* data = nullptr; UINT32 frames = 0; DWORD flags = 0; UINT64 qpcPos = 0;
                if (FAILED(cap->GetBuffer(&data, &frames, &flags, nullptr, &qpcPos))) break;
                int64_t at = qpcPos ? ((int64_t)qpcPos - r->t0) * RATE / 10000000LL : have;
                have = fed + (int64_t)pending.size() / 2;
                if (at > have + 480) pending.insert(pending.end(), (size_t)(at - have) * 2, 0);   // gap: silence
                if (at + (int64_t)frames > have) {
                    int64_t skip = std::max<int64_t>(0, have - at);                                // overlap: drop the start
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) pending.insert(pending.end(), (size_t)(frames - skip) * 2, 0);
                    else pending.insert(pending.end(), (int16_t*)data + skip * 2, (int16_t*)data + frames * 2);
                }
                cap->ReleaseBuffer(frames);
                have = fed + (int64_t)pending.size() / 2;
            }
        }
        // nothing playing: Windows sends no packets, so keep the timeline moving with silence
        int64_t behind = nowFrames() - RATE / 10 - have;
        if (behind > 0) pending.insert(pending.end(), (size_t)behind * 2, 0);
        feed(false);
        Sleep(10);
    }
    if (client) client->Stop();
}

// ------------------------------------------------------------------ session thread
static void RecLoop(Recorder* r) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    auto fail = [&](const std::string& e) { SetStatus(State::Error, e); };

    if (!CreateDevice(*r)) { fail(r->error); MFShutdown(); return; }
    HMONITOR mon = r->target ? nullptr : MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    if (!StartCapture(*r, r->target, mon)) { fail(r->error); MFShutdown(); return; }

    // output size: 720p / 1080p by height (keeping the window's shape), or the window's own size
    auto sz = r->item.Size();
    int w = std::max(64, sz.Width), h = std::max(64, sz.Height);
    int targetH = r->quality == 0 ? 720 : r->quality == 1 ? 1080 : h;
    targetH = std::min(targetH, std::max(h, 720));
    int targetW = (int)std::lround((double)w * targetH / h);
    targetW = std::min(targetW, 4096);
    r->outW = targetW & ~15; r->outH = targetH & ~1;   // most encoders want width % 16 == 0
    if (r->outW < 64) r->outW = 64;
    { std::lock_guard lk(g_bufMx); g_outW = r->outW; g_outH = r->outH; g_fps = r->fps; g_keep = (int64_t)r->seconds * 10000000LL; g_vid.clear(); g_aud.clear(); g_audType = nullptr; }

    if (!SetupEncoder(*r)) { fail(r->error); StopCapture(*r); MFShutdown(); return; }
    r->t0 = Qpc100ns();
    if (r->audioMode > 0) { r->audioRun = true; r->audioThread = std::thread(AudioLoop, r); }
    {
        std::string enc; { std::lock_guard lk(g_stMx); enc = g_encoder; }
        SetStatus(State::Recording, "Recording " + std::to_string(r->outW) + "x" + std::to_string(r->outH) + " at " + std::to_string(r->fps) + " fps");
    }

    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    const int64_t frameDur = 10000000LL / r->fps;
    int64_t nextFrame = Qpc100ns();
    int64_t frameNo = 0;
    while (r->run) {
        // you switched clients: keep the same encoder and buffer, just film the other window from here on,
        // so a clip that spans the switch plays like a cut from one POV to the other
        if (HWND sw = r->swapTo.exchange(nullptr); sw && sw != r->target) {
            bool ok;
            { std::lock_guard cl(r->capMx); StopCapture(*r); ok = StartCapture(*r, sw, nullptr); }
            if (!ok) { fail(r->error); break; }
            r->target = sw;
            util::Log("replay: now filming another client (buffer kept)");
            try { OnFrame(*r); } catch (...) {}
        }
        if (r->async && r->encEvents) {
            for (;;) {
                com_ptr<IMFMediaEvent> ev;
                if (r->encEvents->GetEvent(MF_EVENT_FLAG_NO_WAIT, ev.put()) != S_OK) break;
                MediaEventType t = 0; ev->GetType(&t);
                if (t == METransformNeedInput) ++r->needInput;
                else if (t == METransformHaveOutput) DrainOutput(*r);
            }
        }
        int64_t now = Qpc100ns();
        if (now >= nextFrame) {
            if (!r->async || r->needInput > 0) {
                FeedFrame(*r, frameNo * frameDur);
                if (r->async) --r->needInput;
            }
            ++frameNo;
            nextFrame = r->t0 + frameNo * frameDur;
            if (nextFrame < now - frameDur * 4) {   // fell behind (sleep, debugger): skip ahead
                frameNo = (now - r->t0) / frameDur + 1;
                nextFrame = r->t0 + frameNo * frameDur;
            }
        }
        int64_t wait = std::max<int64_t>(0, std::min<int64_t>(nextFrame - Qpc100ns(), 20000));
        if (timer) {
            LARGE_INTEGER due; due.QuadPart = -wait;
            SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(timer, 30);
        } else Sleep(1);
    }
    if (timer) CloseHandle(timer);
    r->audioRun = false;
    if (r->audioThread.joinable()) r->audioThread.join();
    StopCapture(*r);
    if (r->enc) {
        r->enc->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        r->enc->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        if (auto sh = r->enc.try_as<IMFShutdown>()) sh->Shutdown();
    }
    r->enc = nullptr; r->encEvents = nullptr;
    r->nv12.clear(); r->vp = nullptr; r->vpEnum = nullptr; r->latest = nullptr; r->staging = nullptr;
    if (r->mgr) r->mgr = nullptr;
    MFShutdown();
}

static void StopRecorder() {
    std::unique_ptr<Recorder> r;
    { std::lock_guard lk(g_recMx); r = std::move(g_rec); }
    if (!r) return;
    r->run = false;
    if (r->thread.joinable()) r->thread.join();
}

static void StartRecorder(HWND target, DWORD pid, const ReplayCfg& c) {
    auto r = std::make_unique<Recorder>();
    r->target = target; r->pid = pid;
    r->fps = c.fps == 30 ? 30 : 60;
    r->quality = std::clamp(c.quality, 0, 2);
    r->audioMode = std::clamp(c.audio, 0, 2);
    r->seconds = std::clamp(c.seconds, 5, 300);
    r->run = true;
    Recorder* raw = r.get();
    r->thread = std::thread(RecLoop, raw);
    std::lock_guard lk(g_recMx);
    g_rec = std::move(r);
}

// ------------------------------------------------------------------ save
static std::string Safe(std::string s) {
    for (auto& c : s) if (strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32) c = ' ';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    return s.size() > 60 ? s.substr(0, 60) : s;
}

static bool WriteMp4(const fs::path& out, double seconds, std::string& err, double* gotSeconds = nullptr) {
    std::vector<Pkt> v, a;
    com_ptr<IMFMediaType> vt, at;
    {
        std::lock_guard lk(g_bufMx);
        if (g_vid.empty() || !g_vidType) { err = "Nothing recorded yet"; return false; }
        int64_t newest = g_vid.back().t;
        int64_t cutoff = newest - (int64_t)(seconds * 1e7);
        // start at the last keyframe at or before the cut-off, so the clip is at least as long as asked
        size_t start = g_vid.size();
        for (size_t i = 0; i < g_vid.size(); ++i) if (g_vid[i].key && (g_vid[i].t <= cutoff || start == g_vid.size())) start = i;
        if (start == g_vid.size()) { err = "Waiting for the first keyframe"; return false; }
        v.assign(g_vid.begin() + start, g_vid.end());
        for (auto& p : g_aud) if (p.t >= v.front().t && p.t <= newest) a.push_back(p);
        vt = g_vidType; at = g_audType;
    }
    UINT32 hs = 0;
    if (FAILED(vt->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &hs)) || !hs) { err = "The encoder hasn't produced its stream header yet"; return false; }

    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    com_ptr<IMFAttributes> attrs;
    MFCreateAttributes(attrs.put(), 2);
    attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    com_ptr<IMFSinkWriter> w;
    HRESULT hr = MFCreateSinkWriterFromURL(out.c_str(), nullptr, attrs.get(), w.put());
    DWORD vs = 0, as = 0;
    if (SUCCEEDED(hr)) hr = w->AddStream(vt.get(), &vs);
    if (SUCCEEDED(hr)) hr = w->SetInputMediaType(vs, vt.get(), nullptr);
    bool audio = at && !a.empty();
    if (SUCCEEDED(hr) && audio) {
        if (FAILED(w->AddStream(at.get(), &as)) || FAILED(w->SetInputMediaType(as, at.get(), nullptr))) { audio = false; util::Log("replay: audio stream refused, saving without sound"); }
    }
    if (SUCCEEDED(hr)) hr = w->BeginWriting();
    if (FAILED(hr)) { err = "Couldn't create the video file (" + std::to_string((unsigned)hr) + ")"; MFShutdown(); return false; }

    int64_t base = v.front().t;
    auto write = [&](DWORD stream, const Pkt& p) {
        com_ptr<IMFSample> s; com_ptr<IMFMediaBuffer> b;
        MFCreateSample(s.put());
        MFCreateMemoryBuffer((DWORD)p.data->size(), b.put());
        BYTE* d = nullptr; b->Lock(&d, nullptr, nullptr); memcpy(d, p.data->data(), p.data->size()); b->Unlock();
        b->SetCurrentLength((DWORD)p.data->size());
        s->AddBuffer(b.get());
        s->SetSampleTime(std::max<int64_t>(0, p.t - base));
        s->SetSampleDuration(p.d);
        if (p.key) s->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
        return w->WriteSample(stream, s.get());
    };
    size_t ai = 0;
    for (auto& p : v) {
        while (audio && ai < a.size() && a[ai].t <= p.t) write(as, a[ai++]);
        if (FAILED(write(vs, p))) { err = "Writing the video failed"; break; }
    }
    while (audio && ai < a.size()) write(as, a[ai++]);
    hr = w->Finalize();
    w = nullptr;
    MFShutdown();
    if (gotSeconds) *gotSeconds = (v.back().t + v.back().d - base) / 1e7;
    if (FAILED(hr) && err.empty()) err = "Finishing the video file failed";
    return err.empty();
}

void Save() {
    if (g_saving.exchange(true)) return;
    ReplayCfg c;
    { std::lock_guard lk(config::Mutex()); c = config::Get().replay; }
    if (GetState() != State::Recording) {
        g_saving = false;
        card::Spec s; s.kind = card::kReplay; s.title = lang::T("Instant replay isn't recording");
        s.body = lang::T("Turn it on in Noirstrap > Replay."); s.seconds = 4;
        card::Show(s);
        return;
    }
    DWORD pid = games::LastFocused();
    games::Client gc; std::string game;
    if (games::ClientFor(pid, gc) && gc.inGame) game = games::GameInfo(gc.universeId).name;
    std::thread([c, game] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        fs::path dir = Folder();
        util::MakeDirs(dir);
        time_t t = time(nullptr); tm lt{}; localtime_s(&lt, &t);
        char stamp[64]; strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M-%S", &lt);
        std::string name = (game.empty() ? std::string("Roblox") : Safe(game)) + " " + stamp + ".mp4";
        fs::path out = dir / util::Widen(name);
        std::string err; double got = 0;
        bool ok = WriteMp4(out, c.seconds, err, &got);
        std::error_code ec;
        uint64_t bytes = ok ? fs::file_size(out, ec) : 0;
        util::Log("replay: %s %s (%.1f s, %s)", ok ? "saved" : "save failed:", ok ? util::Narrow(out.wstring()).c_str() : err.c_str(), got,
                  util::FormatBytes(bytes).c_str());
        if (c.showCard || !ok) {
            card::Spec s; s.kind = card::kReplay;
            if (ok) {
                s.title = lang::T("Clip saved");
                char b[96]; snprintf(b, sizeof b, lang::T("Last %.0f s  ·  %s"), got, util::FormatBytes(bytes).c_str());
                s.body = b;
                s.sub = game;
                s.buttons = { lang::T("Show in folder"), lang::T("Play") };
                fs::path o = out;
                s.onButton = [o](int b) {
                    if (b == 0) { std::wstring arg = L"/select,\"" + o.wstring() + L"\""; ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL); }
                    else if (b == 1) ShellExecuteW(nullptr, L"open", o.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                s.seconds = 6;
            } else {
                s.title = lang::T("Couldn't save the clip");
                s.body = lang::T(err);
                s.seconds = 5;
            }
            card::Show(s);
        }
        if (!ok) { std::error_code e2; fs::remove(out, e2); }
        g_saving = false;
        CoUninitialize();
    }).detach();
}

// ------------------------------------------------------------------ control
static ReplayCfg g_applied;
static bool g_haveApplied = false;
static HWND g_target = nullptr;
static uint64_t g_retryAt = 0;

void Start() {}

void Update() {
    ReplayCfg c;
    { std::lock_guard lk(config::Mutex()); c = config::Get().replay; }
    auto s = sysmon::Get();
    // record the client you're in (or were last in)
    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0; GetWindowThreadProcessId(fg, &fgPid);
    HWND want = nullptr; DWORD wantPid = 0;
    for (auto& r : s.roblox) if (r.pid == fgPid && r.hwnd) { want = r.hwnd; wantPid = r.pid; }
    if (!want) {
        for (auto& r : s.roblox) if (r.hwnd == g_target && IsWindow(g_target)) { want = r.hwnd; wantPid = r.pid; }
        if (!want) for (auto& r : s.roblox) if (r.hwnd) { want = r.hwnd; wantPid = r.pid; break; }
    }
    // anti-AFK hopping to your other clients for a second isn't you switching: keep filming yours
    if (afk::Visiting() && g_target && IsWindow(g_target))
        for (auto& r : s.roblox) if (r.hwnd == g_target) { want = r.hwnd; wantPid = r.pid; }

    bool running;
    { std::lock_guard lk(g_recMx); running = g_rec != nullptr; }
    bool settingsChanged = g_haveApplied && (c.fps != g_applied.fps || c.quality != g_applied.quality || c.audio != g_applied.audio || c.seconds != g_applied.seconds);
    if (!c.enabled || !want) {
        if (running) StopRecorder();
        g_target = nullptr;
        SetStatus(c.enabled ? State::Waiting : State::Off, c.enabled ? "Waiting for a Roblox window" : "Off");
        return;
    }
    if (GetState() == State::Error && running) {
        StopRecorder(); running = false;
        g_retryAt = GetTickCount64() + 15000;
    }
    if (running && settingsChanged) { StopRecorder(); running = false; }
    if (running && want != g_target) {   // another client: same recording, it just films that one now
        std::lock_guard lk(g_recMx);
        if (g_rec) { g_rec->pid = wantPid; g_rec->swapTo = want; }
        g_target = want;
    }
    if (!running && GetTickCount64() >= g_retryAt) {
        g_target = want;
        g_applied = c; g_haveApplied = true;
        SetStatus(State::Waiting, "Starting");
        StartRecorder(want, wantPid, c);
    }
}

void Stop() { StopRecorder(); SetStatus(State::Off, "Off"); }

State GetState() { return (State)g_state.load(); }
std::string Describe() { std::lock_guard lk(g_stMx); return g_status; }
std::string Encoder() { std::lock_guard lk(g_stMx); return g_encoder; }

double Buffered() {
    std::lock_guard lk(g_bufMx);
    if (g_vid.size() < 2) return 0;
    return std::min((g_vid.back().t - g_vid.front().t) / 1e7, g_keep / 1e7);
}

std::vector<Clip> Clips() {
    std::vector<Clip> r;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(Folder(), ec)) {
        if (!e.is_regular_file() || e.path().extension() != L".mp4") continue;
        Clip c; c.path = e.path(); c.name = util::Narrow(e.path().stem().wstring());
        c.bytes = e.file_size(ec);
        auto ft = e.last_write_time(ec);
        c.when = std::chrono::duration_cast<std::chrono::seconds>(ft.time_since_epoch()).count() - 11644473600LL;
        r.push_back(c);
    }
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.when > b.when; });
    if (r.size() > 50) r.resize(50);
    return r;
}

// Test window: a layered window (its picture is handed to Windows as a bitmap, so it exists even far
// off-screen), animated, never activated: a test never touches what's on screen.
static void PaintTest(HWND h, int f) {
    const bool second = GetWindowLongPtrW(h, GWLP_USERDATA) == 2;   // the "other client": dark red, smaller
    const int W = second ? 1280 : 1600, H = second ? 1000 : 900;
    HDC scr = GetDC(nullptr), mem = CreateCompatibleDC(scr);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    uint32_t* px = (uint32_t*)bits;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int r = (x * 255 / W), g = (y * 255 / H), b = ((x + y + f * 6) % 255);
            bool box = x > (f * 8) % (W - 200) && x < (f * 8) % (W - 200) + 200 && y > 300 && y < 500;
            px[y * W + x] = box ? 0xFFFFFFFF : second ? 0xFF900000u : (0xFF000000u | (r << 16) | (g << 8) | b);
        }
    POINT dst{ 32000, 32000 }, src{ 0, 0 }; SIZE sz{ W, H };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(h, scr, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, old); DeleteObject(dib); DeleteDC(mem); ReleaseDC(nullptr, scr);
}

static LRESULT CALLBACK TestProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static int f = 0;
    if (m == WM_TIMER) { PaintTest(h, ++f); return 0; }
    return DefWindowProcW(h, m, w, l);
}

void SelfTest(double seconds, const std::wstring& out) {
    WNDCLASSW wc{}; wc.lpfnWndProc = TestProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirReplayTest";
    RegisterClassW(&wc);
    HWND wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Replay test", WS_POPUP,
                               32000, 32000, 1600, 900, nullptr, nullptr, wc.hInstance, nullptr);
    PaintTest(wnd, 0);
    ShowWindow(wnd, SW_SHOWNOACTIVATE);
    SetTimer(wnd, 1, 16, nullptr);
    // a second "client" window: halfway through, the recording switches to it (as if you tabbed over)
    HWND wnd2 = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Replay test 2", WS_POPUP,
                                32000, 32000, 1280, 1000, nullptr, nullptr, wc.hInstance, nullptr);
    SetWindowLongPtrW(wnd2, GWLP_USERDATA, 2);
    PaintTest(wnd2, 0);
    ShowWindow(wnd2, SW_SHOWNOACTIVATE);
    SetTimer(wnd2, 1, 16, nullptr);
    util::Log("replay-test: off-screen test window, audio = this process (silence)");
    ReplayCfg c; c.enabled = true; c.seconds = (int)seconds + 2; c.quality = 1; c.fps = 60; c.audio = 1;
    StartRecorder(wnd, GetCurrentProcessId(), c);
    uint64_t end = GetTickCount64() + (uint64_t)(seconds * 1000) + 800;
    uint64_t half = GetTickCount64() + (uint64_t)(seconds * 500) + 400; bool swapped = false;
    while (GetTickCount64() < end) {
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        if (!swapped && GetTickCount64() >= half) { swapped = true; std::lock_guard lk(g_recMx); if (g_rec) g_rec->swapTo = wnd2; util::Log("replay-test: switching to window 2"); }
        Sleep(5);
    }
    size_t nv, na; { std::lock_guard lk(g_bufMx); nv = g_vid.size(); na = g_aud.size(); }
    util::Log("replay-test: state=%d status=%s encoder=%s buffered=%.1f s video=%zu audio=%zu", (int)GetState(), Describe().c_str(),
              Encoder().c_str(), Buffered(), nv, na);
    // what the capture itself delivered (before any conversion), as a BMP
    {
        std::lock_guard lk(g_recMx);
        Recorder* r = g_rec.get();
        std::lock_guard lk2(r->texMx);
        if (r->latest) {
            D3D11_TEXTURE2D_DESC d; r->latest->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
            com_ptr<ID3D11Texture2D> st;
            if (SUCCEEDED(r->dev->CreateTexture2D(&d, nullptr, st.put()))) {
                r->ctx->CopyResource(st.get(), r->latest.get());
                D3D11_MAPPED_SUBRESOURCE m;
                if (SUCCEEDED(r->ctx->Map(st.get(), 0, D3D11_MAP_READ, 0, &m))) {
                    uint64_t sum = 0;
                    BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{ sizeof ih, (LONG)d.Width, -(LONG)d.Height, 1, 32, BI_RGB };
                    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih;
                    std::string bmp((const char*)&fh, sizeof fh); bmp.append((const char*)&ih, sizeof ih);
                    for (UINT y = 0; y < d.Height; ++y) {
                        const char* row = (const char*)m.pData + y * m.RowPitch;
                        bmp.append(row, d.Width * 4);
                        for (UINT x = 0; x < d.Width; x += 16) sum += (uint8_t)row[x * 4 + 1];
                    }
                    r->ctx->Unmap(st.get(), 0);
                    fs::path cp = out; cp.replace_extension(L".capture.bmp");
                    util::WriteFileBytes(cp, bmp);
                    util::Log("replay-test: capture %ux%u, green sum %llu", d.Width, d.Height, (unsigned long long)sum);
                }
            }
        } else util::Log("replay-test: no captured frame");
    }
    std::string err; double got = 0;
    bool ok = WriteMp4(out, seconds, err, &got);
    std::error_code ec;
    util::Log("replay-test: save %s (%.1f s, %llu bytes) %s", ok ? "ok" : "FAILED", got, ok ? (unsigned long long)fs::file_size(out, ec) : 0ULL, err.c_str());
    StopRecorder();
    DestroyWindow(wnd); DestroyWindow(wnd2);
    if (!ok) return;
    // read it back: stream info, frame count, and the middle frame as a BMP next to it
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    {
        com_ptr<IMFAttributes> a; MFCreateAttributes(a.put(), 1);
        a->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        com_ptr<IMFSourceReader> rd;
        if (SUCCEEDED(MFCreateSourceReaderFromURL(out.c_str(), a.get(), rd.put()))) {
            PROPVARIANT dur; PropVariantInit(&dur);
            rd->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &dur);
            com_ptr<IMFMediaType> rgb; MFCreateMediaType(rgb.put());
            rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            rd->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, rgb.get());
            com_ptr<IMFMediaType> aud; bool hasAudio = SUCCEEDED(rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, aud.put()));
            com_ptr<IMFMediaType> cur; rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, cur.put());
            UINT32 w = 0, h = 0; MFGetAttributeSize(cur.get(), MF_MT_FRAME_SIZE, &w, &h);
            int frames = 0, saved = 0;
            for (;;) {
                DWORD fl = 0; LONGLONG ts = 0; com_ptr<IMFSample> smp;
                if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &fl, &ts, smp.put())) || (fl & MF_SOURCE_READERF_ENDOFSTREAM)) break;
                if (!smp) continue;
                ++frames;
                if (saved < 2 && ts >= (LONGLONG)(dur.uhVal.QuadPart * (saved ? 3 : 1) / 4)) {
                    com_ptr<IMFMediaBuffer> b; smp->ConvertToContiguousBuffer(b.put());
                    BYTE* px = nullptr; DWORD len = 0; b->Lock(&px, nullptr, &len);
                    BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{ sizeof ih, (LONG)w, -(LONG)h, 1, 32, BI_RGB };
                    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + w * h * 4;
                    std::string bmp((const char*)&fh, sizeof fh); bmp.append((const char*)&ih, sizeof ih); bmp.append((const char*)px, std::min<DWORD>(len, w * h * 4));
                    b->Unlock();
                    fs::path bp = out; bp.replace_extension(saved ? L".late.bmp" : L".early.bmp");
                    util::WriteFileBytes(bp, bmp);
                    ++saved;
                }
            }
            util::Log("replay-test: read back %ux%u, %.2f s, %d frames, audio=%d", w, h, dur.uhVal.QuadPart / 1e7, frames, hasAudio);
        } else util::Log("replay-test: Media Foundation couldn't open the file");
    }
    MFShutdown();
}

}
