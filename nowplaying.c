/* Now Playing - a music-themed Windows screensaver (.scr)
 *   /s          run full screen
 *   /p <hwnd>   draw in the Screen Saver Settings preview box
 *   /c          settings (About box)
 *
 * - Song and artist come from the Spotify desktop app's window title.
 * - Album art is looked up with Apple's public iTunes Search API.
 * - The equalizer follows the real spectrum of the default Windows playback device.
 * - A clock shows when nothing is playing.
 * - Diagnostics are written to %TEMP%\NowPlaying.log.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <winsock2.h>
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <wincodec.h>
#include <winhttp.h>
#include <wchar.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include "np_core.h"

/* IAudioMeterInformation (MinGW only declares it for C++) */
DEFINE_GUID(IID_IAudioMeterInformation_, 0xC02216F6, 0x8C67, 0x4B5B, 0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64);
typedef struct AudioMeter AudioMeter;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(AudioMeter *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(AudioMeter *);
    ULONG   (STDMETHODCALLTYPE *Release)(AudioMeter *);
    HRESULT (STDMETHODCALLTYPE *GetPeakValue)(AudioMeter *, float *);
} AudioMeterVtbl;
struct AudioMeter { const AudioMeterVtbl *lpVtbl; };

static NP g;
static HBITMAP g_dib; static HDC g_memdc; static uint32_t *g_bits;
static BOOL g_preview; static POINT g_start; static BOOL g_haveStart;
static DWORD g_startTick;
static RECT g_main;                         /* primary monitor, in window coordinates */
static HFONT g_fTitle, g_fArtist, g_fSmall, g_fClock, g_fTopClock, g_fNext, g_fTime;
static AudioMeter *g_meter;
static WCHAR g_song[512], g_artist[512];    /* empty when nothing is playing */

/* Layout, as fractions of the main screen. */
typedef struct {
    int portrait;
    float barBase, barWidth, barHeight;     /* equalizer */
    float textTop;                          /* where the song text starts */
} Layout;
static Layout g_lay, g_layArt;              /* without / with album art */
static int g_artSize, g_artX, g_artY;       /* album art box, pixels */
static float g_embBigX, g_embBigY, g_embBigR;     /* big emblem when nothing plays */
static float g_embSmX, g_embSmY, g_embSmR;        /* small emblem while a song plays */

/* album art, filled in by a worker thread */
static CRITICAL_SECTION g_artLock;
static uint32_t *g_art;                     /* album cover, g_artSize x g_artSize BGRA, or NULL */
static uint32_t *g_artistPic;               /* artist photo, same size, or NULL */
static uint32_t *g_mix;                     /* scratch buffer for the crossfade */
static DWORD g_artTick;                     /* when the pictures arrived */
static LONG g_artGen;                       /* bumps on every song change */
static int g_artShownGen = -1;

/* ---------- log ---------- */
static FILE *g_log;
static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "%02d:%02d:%02d  ", st.wHour, st.wMinute, st.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
static void log_open(void) {
    char path[MAX_PATH];
    DWORD n = GetTempPathA(MAX_PATH, path);
    if (!n || n > MAX_PATH - 20) return;
    lstrcatA(path, "NowPlaying.log");
    g_log = fopen(path, "w");
    logf_("Now Playing started");
    WCHAR dn[128]; DWORD need;
    if (GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, dn, sizeof(dn), &need)) {
        char a[256]; WideCharToMultiByte(CP_UTF8, 0, dn, -1, a, 256, NULL, NULL);
        logf_("running on desktop \"%s\"", a);
    }
}

/* ---------- loudness of the default speakers ---------- */
static void meter_open(void) {
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                  &IID_IMMDeviceEnumerator, (void **)&en);
    if (FAILED(hr)) { logf_("audio: no device enumerator (0x%08lx)", hr); return; }
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eMultimedia, &dev);
    if (FAILED(hr)) { logf_("audio: no default speakers (0x%08lx)", hr); IMMDeviceEnumerator_Release(en); return; }
    hr = IMMDevice_Activate(dev, &IID_IAudioMeterInformation_, CLSCTX_ALL, NULL, (void **)&g_meter);
    logf_(SUCCEEDED(hr) ? "audio: level meter ready" : "audio: level meter failed (0x%08lx)", hr);
    if (FAILED(hr)) g_meter = NULL;
    IMMDevice_Release(dev);
    IMMDeviceEnumerator_Release(en);
}
static float g_peakMax; static DWORD g_peakLogTick;
static float meter_peak(void) {
    float p = 0;
    if (!g_meter || FAILED(g_meter->lpVtbl->GetPeakValue(g_meter, &p))) return -1;
    if (p > g_peakMax) g_peakMax = p;
    if (GetTickCount() - g_peakLogTick > 10000) {    /* loudest level each 10 s */
        logf_("audio: loudest level in last 10 s = %.3f", g_peakMax);
        g_peakMax = 0; g_peakLogTick = GetTickCount();
    }
    return p;
}

/* ---------- real spectrum: capture what the speakers play ---------- */
#define FFT_N 4096
static IAudioClient *g_ac; static IAudioCaptureClient *g_cc;
static int g_chans, g_isFloat, g_sampleBits, g_frameBytes; static float g_rate;
static float g_ring[FFT_N]; static int g_ringPos;
static float g_bands[NP_BARS]; static float g_agc = 0.35f;
static DWORD g_lastAudio, g_audioCheckTick;
static BOOL g_haveAudio, g_newAudio;
static LPWSTR g_audioDeviceId;

static void capture_close(void) {
    if (g_ac) IAudioClient_Stop(g_ac);
    if (g_cc) { IAudioCaptureClient_Release(g_cc); g_cc = NULL; }
    if (g_ac) { IAudioClient_Release(g_ac); g_ac = NULL; }
    if (g_audioDeviceId) { CoTaskMemFree(g_audioDeviceId); g_audioDeviceId = NULL; }
    if (g_meter) { g_meter->lpVtbl->Release(g_meter); g_meter = NULL; }
    memset(g_ring, 0, sizeof(g_ring)); memset(g_bands, 0, sizeof(g_bands));
    g_ringPos = 0; g_haveAudio = g_newAudio = FALSE; g_agc = 0.35f;
}

static HRESULT default_output(IMMDevice **dev) {
    IMMDeviceEnumerator *en = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                  &IID_IMMDeviceEnumerator, (void **)&en);
    if (SUCCEEDED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eMultimedia, dev);
    if (en) IMMDeviceEnumerator_Release(en);
    return hr;
}

static void capture_open(void) {
    IMMDevice *dev = NULL; WAVEFORMATEX *wf = NULL;
    g_audioCheckTick = GetTickCount();
    HRESULT hr = default_output(&dev);
    if (SUCCEEDED(hr)) hr = IMMDevice_GetId(dev, &g_audioDeviceId);
    if (SUCCEEDED(hr)) hr = IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&g_ac);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetMixFormat(g_ac, &wf);
    if (SUCCEEDED(hr)) {
        g_chans = wf->nChannels; g_rate = (float)wf->nSamplesPerSec;
        g_sampleBits = wf->wBitsPerSample; g_frameBytes = wf->nBlockAlign;
        BOOL ext = wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22;
        g_isFloat = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
            (ext && IsEqualGUID(&((WAVEFORMATEXTENSIBLE *)wf)->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT));
        BOOL pcm = wf->wFormatTag == WAVE_FORMAT_PCM ||
            (ext && IsEqualGUID(&((WAVEFORMATEXTENSIBLE *)wf)->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM));
        BOOL supported = g_isFloat ? (g_sampleBits == 32 || g_sampleBits == 64) :
            (pcm && (g_sampleBits == 8 || g_sampleBits == 16 || g_sampleBits == 24 || g_sampleBits == 32));
        if (!supported || !g_chans || g_rate < 1000 ||
            g_frameBytes < g_chans * (g_sampleBits / 8)) {
            logf_("audio: unsupported mix format (tag %u, %d-bit)", wf->wFormatTag, g_sampleBits);
            hr = E_NOTIMPL;
        } else
            hr = IAudioClient_Initialize(g_ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                         2000000 /* 200 ms */, 0, wf, NULL);
    }
    if (SUCCEEDED(hr)) hr = IAudioClient_GetService(g_ac, &IID_IAudioCaptureClient, (void **)&g_cc);
    if (SUCCEEDED(hr)) hr = IAudioClient_Start(g_ac);
    if (SUCCEEDED(hr)) {
        logf_("audio: capturing speakers for the equalizer (%d Hz, %d channels, %s %d-bit)",
              (int)g_rate, g_chans, g_isFloat ? "float" : "integer", g_sampleBits);
        meter_open();
    } else {
        logf_("audio: capture failed (0x%08lx); EQ stays still, retrying in 2 seconds", hr);
        capture_close();
    }
    if (wf) CoTaskMemFree(wf);
    if (dev) IMMDevice_Release(dev);
}

/* Reconnect if Windows changes outputs, e.g. after Bluetooth or HDMI connects. */
static void capture_check(void) {
    if (GetTickCount() - g_audioCheckTick < 2000) return;
    g_audioCheckTick = GetTickCount();
    if (!g_cc) { capture_open(); return; }
    IMMDevice *dev = NULL; LPWSTR id = NULL;
    HRESULT hr = default_output(&dev);
    if (SUCCEEDED(hr)) hr = IMMDevice_GetId(dev, &id);
    BOOL changed = FAILED(hr) || !id || !g_audioDeviceId || wcscmp(id, g_audioDeviceId) != 0;
    if (id) CoTaskMemFree(id);
    if (dev) IMMDevice_Release(dev);
    if (changed) {
        logf_("audio: default output changed; reconnecting");
        capture_close(); capture_open();
    }
}

static float read_sample(const BYTE *p) {
    if (g_isFloat) {
        float v;
        if (g_sampleBits == 32) memcpy(&v, p, sizeof(v));
        else { double d; memcpy(&d, p, sizeof(d)); v = (float)d; }
        if (!isfinite(v)) return 0;
        return fmaxf(-1.0f, fminf(1.0f, v));
    }
    if (g_sampleBits == 8) return ((int)p[0] - 128) / 128.0f;
    if (g_sampleBits == 16) { int16_t s; memcpy(&s, p, sizeof(s)); return s / 32768.0f; }
    if (g_sampleBits == 24) {
        int32_t s = (int32_t)p[0] | ((int32_t)p[1] << 8) | ((int32_t)p[2] << 16);
        if (s & 0x800000) s -= 0x1000000;
        return s / 8388608.0f;
    }
    int32_t s; memcpy(&s, p, sizeof(s)); return s / 2147483648.0f;
}

/* Read whatever audio arrived since the last frame into the ring buffer. */
static HRESULT capture_read(void) {
    UINT32 n;
    HRESULT hr = S_OK;
    while (g_cc && SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(g_cc, &n)) && n) {
        BYTE *data; UINT32 frames; DWORD flags;
        hr = IAudioCaptureClient_GetBuffer(g_cc, &data, &frames, &flags, NULL, NULL);
        if (FAILED(hr)) return hr;
        if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) {
            memset(g_ring, 0, sizeof(g_ring)); g_ringPos = 0;
        }
        for (UINT32 f = 0; f < frames; f++) {
            float v = 0;
            if (data && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                const BYTE *frame = data + (size_t)f * g_frameBytes;
                for (int ch = 0; ch < g_chans; ch++)
                    v += read_sample(frame + ch * (g_sampleBits / 8));
                v /= g_chans;
            }
            g_ring[g_ringPos] = v; g_ringPos = (g_ringPos + 1) % FFT_N;
        }
        hr = IAudioCaptureClient_ReleaseBuffer(g_cc, frames);
        if (FAILED(hr)) return hr;
        if (frames) {
            g_newAudio = TRUE;
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                g_lastAudio = GetTickCount(); g_haveAudio = TRUE;
            }
        }
    }
    return hr;
}

static void fft(float *re, float *im, int n) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -6.2831853f / len, wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                float ur = re[i + k], ui = im[i + k];
                float vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                float vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                float nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
            }
        }
    }
}

/* turn the latest audio into NP_BARS levels, 40 Hz .. 16 kHz on a log scale */
static const float *spectrum(void) {
    capture_check();
    if (!g_cc) return g_bands;
    HRESULT hr = capture_read();
    if (FAILED(hr)) {
        logf_("audio: capture interrupted (0x%08lx); retrying", hr);
        capture_close(); g_audioCheckTick = GetTickCount();
        return g_bands;
    }
    if (!g_haveAudio || GetTickCount() - g_lastAudio > 200) {
        memset(g_bands, 0, sizeof(g_bands)); return g_bands;
    }
    static DWORD lastFFT;
    DWORD now = GetTickCount();
    if (!g_newAudio || now - lastFFT < 30) return g_bands;
    lastFFT = now; g_newAudio = FALSE;
    static float re[FFT_N], im[FFT_N], window[FFT_N];
    static BOOL windowReady;
    if (!windowReady) {
        for (int i = 0; i < FFT_N; i++)
            window[i] = 0.5f - 0.5f * cosf(6.2831853f * i / (FFT_N - 1));
        windowReady = TRUE;
    }
    for (int i = 0; i < FFT_N; i++) {
        re[i] = g_ring[(g_ringPos + i) % FFT_N] * window[i]; im[i] = 0;
    }
    fft(re, im, FFT_N);
    float lo = 40.0f, hi = fminf(16000.0f, g_rate * 0.5f), binHz = g_rate / FFT_N, top = 0;
    for (int b = 0; b < NP_BARS; b++) {
        float f0 = lo * powf(hi / lo, (float)b / NP_BARS), f1 = lo * powf(hi / lo, (float)(b + 1) / NP_BARS);
        int k0 = (int)(f0 / binHz), k1 = (int)(f1 / binHz);
        if (k1 <= k0) k1 = k0 + 1;
        if (k1 > FFT_N / 2) k1 = FFT_N / 2;
        float m = 0;
        for (int k = k0; k < k1; k++) { float mag = sqrtf(re[k] * re[k] + im[k] * im[k]); if (mag > m) m = mag; }
        m *= 1.0f + 2.0f * (float)b / NP_BARS;          /* treble is naturally quieter: lift it */
        /* Keep transients visible instead of compressing most bands into near-identical heights. */
        float amplitude = m / (FFT_N / 4);
        float v = powf(fmaxf(0.0f, amplitude - 0.00015f), 0.55f);
        g_bands[b] = v;
        if (v > top) top = v;
    }
    /* Slow gain lets the beat through while accommodating quiet tracks. */
    if (top > g_agc) g_agc += (top - g_agc) * 0.045f; else g_agc += (top - g_agc) * 0.003f;
    if (g_agc < 0.12f) g_agc = 0.12f;
    for (int b = 0; b < NP_BARS; b++) {
        float v = g_bands[b] / g_agc;
        g_bands[b] = v <= 0 ? 0 : v / (0.30f + v); /* soft peak ceiling, no hard clipping */
    }
    return g_bands;
}

/* ---------- web requests (for album art) ---------- */
static BOOL http_get(const WCHAR *url, char **out, DWORD *outLen) {
    *out = NULL; *outLen = 0;
    WCHAR host[256], path[2048];
    URL_COMPONENTSW uc = { sizeof(uc) };
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    WCHAR extra[2048]; uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(url, 0, 0, &uc)) return FALSE;
    lstrcatW(path, extra);
    BOOL ok = FALSE;
    HINTERNET s = WinHttpOpen(L"NowPlaying/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : NULL;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL,
                      uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r && WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD code = 0, sz = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &sz, NULL);
        if (code == 200) {
            DWORD cap = 65536, len = 0, got;
            char *buf = (char *)malloc(cap + 1);
            while (buf && WinHttpReadData(r, buf + len, cap - len, &got) && got) {
                len += got;
                if (len == cap) { cap *= 2; char *nb = (char *)realloc(buf, cap + 1); if (!nb) { free(buf); buf = NULL; break; } buf = nb; }
                if (len > 8 * 1024 * 1024) break;
            }
            if (buf) { buf[len] = 0; *out = buf; *outLen = len; ok = TRUE; }
        } else logf_("art: server answered %lu", code);
    } else logf_("art: request failed (error %lu)", GetLastError());
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

/* append text to a URL, percent-encoded as UTF-8 */
static void url_add(WCHAR *dst, int cap, const WCHAR *text) {
    char u8[1024];
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, u8, sizeof(u8), NULL, NULL);
    int at = lstrlenW(dst);
    for (int i = 0; i < n - 1 && at < cap - 4; i++) {
        unsigned char ch = (unsigned char)u8[i];
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.') dst[at++] = ch;
        else if (ch == ' ') dst[at++] = L'+';
        else at += swprintf(dst + at, cap - at, L"%%%02X", ch);
    }
    dst[at] = 0;
}

/* decode an image and scale it to size x size (cropping to a square) */
static uint32_t *decode_art(const char *data, DWORD len, int size) {
    IWICImagingFactory *f = NULL; IWICStream *st = NULL; IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *cv = NULL;
    IWICBitmapClipper *clip = NULL; IWICBitmapScaler *sc = NULL;
    uint32_t *px = NULL; HRESULT hr;
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateStream(f, &st);
    if (SUCCEEDED(hr)) hr = IWICStream_InitializeFromMemory(st, (BYTE *)data, len);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)st, NULL, WICDecodeMetadataCacheOnLoad, &dec);
    if (SUCCEEDED(hr)) hr = IWICBitmapDecoder_GetFrame(dec, 0, &fr);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateFormatConverter(f, &cv);
    if (SUCCEEDED(hr)) hr = IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA,
                                                           WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    if (SUCCEEDED(hr)) hr = IWICBitmapSource_GetSize((IWICBitmapSource *)cv, &w, &h);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateBitmapClipper(f, &clip);
    if (SUCCEEDED(hr)) {
        UINT m = w < h ? w : h;
        WICRect rc = { (INT)(w - m) / 2, (INT)(h - m) / 2, (INT)m, (INT)m };
        hr = IWICBitmapClipper_Initialize(clip, (IWICBitmapSource *)cv, &rc);
    }
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateBitmapScaler(f, &sc);
    if (SUCCEEDED(hr)) hr = IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)clip, size, size, WICBitmapInterpolationModeFant);
    if (SUCCEEDED(hr)) {
        px = (uint32_t *)malloc((size_t)size * size * 4);
        if (px) hr = IWICBitmapSource_CopyPixels((IWICBitmapSource *)sc, NULL, size * 4, size * size * 4, (BYTE *)px);
        if (FAILED(hr)) { free(px); px = NULL; }
    }
    if (FAILED(hr)) logf_("art: could not decode the image (0x%08lx)", hr);
    if (sc) IWICBitmapScaler_Release(sc);
    if (clip) IWICBitmapClipper_Release(clip);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (st) IWICStream_Release(st);
    if (f) IWICImagingFactory_Release(f);
    return px;
}

/* optional logo.png next to the screensaver, premultiplied BGRA, size x size */
static uint32_t *g_logoBig, *g_logoSmall; static int g_logoBigSize, g_logoSmallSize;
static uint32_t *load_logo(const WCHAR *path, int size) {
    IWICImagingFactory *f = NULL; IWICBitmapDecoder *dec = NULL; IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL; IWICBitmapScaler *sc = NULL; uint32_t *px = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateDecoderFromFilename(f, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec);
    if (SUCCEEDED(hr)) hr = IWICBitmapDecoder_GetFrame(dec, 0, &fr);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateFormatConverter(f, &cv);
    if (SUCCEEDED(hr)) hr = IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppPBGRA,
                                                           WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    if (SUCCEEDED(hr)) hr = IWICBitmapSource_GetSize((IWICBitmapSource *)cv, &w, &h);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateBitmapScaler(f, &sc);
    UINT sw = size, sh = size;                         /* keep the aspect ratio, fit in a square */
    if (SUCCEEDED(hr) && w && h) { if (w > h) sh = size * h / w; else sw = size * w / h; if (!sw) sw = 1; if (!sh) sh = 1; }
    if (SUCCEEDED(hr)) hr = IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)cv, sw, sh, WICBitmapInterpolationModeFant);
    if (SUCCEEDED(hr)) {
        uint32_t *tmp = (uint32_t *)malloc((size_t)sw * sh * 4);
        px = (uint32_t *)calloc((size_t)size * size, 4);
        if (tmp && px && SUCCEEDED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)sc, NULL, sw * 4, sw * sh * 4, (BYTE *)tmp))) {
            int ox = (size - sw) / 2, oy = (size - sh) / 2;
            for (UINT y = 0; y < sh; y++) memcpy(px + (oy + y) * size + ox, tmp + y * sw, sw * 4);
        } else { free(px); px = NULL; }
        free(tmp);
    }
    if (sc) IWICBitmapScaler_Release(sc);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (f) IWICImagingFactory_Release(f);
    return px;
}
static void logo_open(int bigSize, int smallSize) {
    WCHAR path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    WCHAR *slash = n ? wcsrchr(path, L'\\') : NULL;
    if (!slash || slash - path > MAX_PATH - 12) return;
    lstrcpyW(slash + 1, L"logo.png");
    g_logoBig = load_logo(path, bigSize);
    if (!g_logoBig) { logf_("logo: no logo.png next to the screensaver, using the built-in emblem"); return; }
    g_logoSmall = load_logo(path, smallSize);
    g_logoBigSize = bigSize; g_logoSmallSize = smallSize;
    logf_("logo: using logo.png");
}

/* find "key":"value" in JSON and copy the value, undoing \/ escapes */
static BOOL json_str(const char *json, const char *key, char *out, int cap) {
    char pat[64]; wsprintfA(pat, "\"%s\":\"", key);
    const char *k = strstr(json, pat);
    if (!k) return FALSE;
    k += lstrlenA(pat);
    int n = 0;
    while (*k && *k != '"' && n < cap - 2) {
        if (k[0] == '\\' && k[1]) {             /* escape: \/ becomes /, others are kept as-is */
            if (k[1] == '/') out[n++] = '/';
            else { out[n++] = k[0]; out[n++] = k[1]; }
            k += 2;
            continue;
        }
        out[n++] = *k++;
    }
    out[n] = 0;
    return n > 0;
}

/* download an image URL (UTF-8) and decode it to size x size */
static uint32_t *fetch_image(const char *u8url, int size) {
    WCHAR w[1100];
    if (!MultiByteToWideChar(CP_UTF8, 0, u8url, -1, w, 1100)) return NULL;
    char *data; DWORD dlen; uint32_t *px = NULL;
    if (http_get(w, &data, &dlen)) { px = decode_art(data, dlen, size); free(data); }
    return px;
}

/* artist photo from Deezer's public search */
static uint32_t *fetch_artist(const WCHAR *artistField, int size) {
    WCHAR artist[512]; lstrcpynW(artist, artistField, 512);
    WCHAR *cut = wcsstr(artist, L", "); if (cut) *cut = 0;          /* first artist only */
    cut = wcsstr(artist, L" & "); if (cut) *cut = 0;
    WCHAR url[2048] = L"https://api.deezer.com/search/artist?limit=1&q=";
    url_add(url, 2048, artist);
    char *json; DWORD jlen; uint32_t *px = NULL;
    if (!http_get(url, &json, &jlen)) return NULL;
    char name[512], pic[1100];
    char want[512]; WideCharToMultiByte(CP_UTF8, 0, artist, -1, want, 512, NULL, NULL);
    if (!json_str(json, "picture_xl", pic, sizeof(pic)) && !json_str(json, "picture_big", pic, sizeof(pic)))
        logf_("artist photo: not found on Deezer");
    else if (strstr(pic, "/artist//"))                              /* Deezer's blank placeholder */
        logf_("artist photo: Deezer has no photo for this artist");
    else if (json_str(json, "name", name, sizeof(name)) && !strchr(name, '\\') && lstrcmpiA(name, want))
        logf_("artist photo: Deezer's best match \"%s\" isn't \"%s\", skipped", name, want);
    else {
        px = fetch_image(pic, size);
        if (px) logf_("artist photo: found");
    }
    free(json);
    return px;
}

#include "spotify.h"

typedef struct { LONG gen; WCHAR artist[512], song[512]; char artUrl[1024], artistId[64]; } ArtJob;

static DWORD WINAPI art_worker(LPVOID arg) {
    ArtJob *job = (ArtJob *)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    /* search with a cleaned-up title: drop " - Remastered 2011", "(feat. X)" and so on */
    WCHAR song[512]; lstrcpynW(song, job->song, 512);
    WCHAR *cut = wcsstr(song, L" - "); if (cut) *cut = 0;
    cut = wcsstr(song, L" ("); if (cut) *cut = 0;
    cut = wcsstr(song, L" ["); if (cut) *cut = 0;
    WCHAR term[1024]; lstrcpynW(term, job->artist, 512); lstrcatW(term, L" "); lstrcatW(term, song);
    WCHAR url[4096] = L"https://itunes.apple.com/search?media=music&entity=song&limit=1&term=";
    url_add(url, 4096, term);

    uint32_t *px = NULL;
    char *json; DWORD jlen;
    if (job->artUrl[0]) {                       /* exact cover from Spotify */
        px = fetch_image(job->artUrl, g_artSize);
        if (px) logf_("art: cover from Spotify");
    }
    if (!px && http_get(url, &json, &jlen)) {
        char *k = strstr(json, "\"artworkUrl100\":\"");
        if (k) {
            k += 17;
            char *e = strchr(k, '"');
            if (e && e - k < 1000) {
                *e = 0;
                char img[1100]; lstrcpynA(img, k, 1000);
                char *sz = strstr(img, "100x100");          /* ask for a bigger picture */
                if (sz) { char rest[1100]; lstrcpyA(rest, sz + 7); *sz = 0; lstrcatA(img, "600x600"); lstrcatA(img, rest); }
                WCHAR wimg[1100];
                MultiByteToWideChar(CP_UTF8, 0, img, -1, wimg, 1100);
                char *data; DWORD dlen;
                if (http_get(wimg, &data, &dlen)) {
                    px = decode_art(data, dlen, g_artSize);
                    free(data);
                    if (px) logf_("art: found");
                }
            }
        } else logf_("art: no match in the iTunes catalogue");
        free(json);
    }
    uint32_t *apic = NULL;
    char aurl[1024];
    if (sp_artist_image(job->artistId, aurl, sizeof(aurl))) {   /* artist photo from Spotify */
        apic = fetch_image(aurl, g_artSize);
        if (apic) logf_("artist photo: from Spotify");
    }
    if (!apic) apic = fetch_artist(job->artist, g_artSize);
    EnterCriticalSection(&g_artLock);
    if (job->gen == g_artGen) {                 /* still the same song? */
        free(g_art); g_art = px; px = NULL;
        free(g_artistPic); g_artistPic = apic; apic = NULL;
        g_artShownGen = job->gen;
        g_artTick = GetTickCount();
    }
    LeaveCriticalSection(&g_artLock);
    free(px); free(apic);
    free(job);
    CoUninitialize();
    return 0;
}

/* ---------- what is Spotify playing? ---------- */
/* The Spotify desktop app titles its window "Artist - Song" while playing,
 * and just "Spotify" / "Spotify Premium" when paused. */
static WCHAR g_found[512]; static BOOL g_sawSpotify, g_loggedDesk;
static BOOL CALLBACK find_spotify(HWND w, LPARAM lp) {
    (void)lp;
    WCHAR title[512];
    /* InternalGetWindowText reads the title without messaging the window,
     * which also works for windows on another desktop */
    if (!InternalGetWindowText(w, title, 512) || !title[0]) return TRUE;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return TRUE;
    WCHAR path[MAX_PATH]; DWORD n = MAX_PATH; BOOL ok = FALSE;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        WCHAR *name = wcsrchr(path, L'\\'); name = name ? name + 1 : path;
        ok = _wcsicmp(name, L"Spotify.exe") == 0;
    }
    CloseHandle(h);
    if (!ok) return TRUE;
    g_sawSpotify = TRUE;
    if (wcsstr(title, L" - ")) { lstrcpynW(g_found, title, 512); return FALSE; }
    return TRUE;
}
static void update_song(void) {
    WCHAR oldSong[512], oldArtist[512];
    lstrcpyW(oldSong, g_song); lstrcpyW(oldArtist, g_artist);
    g_found[0] = 0; g_sawSpotify = FALSE;
    /* When Windows starts the screensaver by itself it runs it on a separate
     * "screen-saver" desktop, where Spotify's window isn't visible to EnumWindows.
     * So also look on the normal desktop ("Default"). */
    EnumWindows(find_spotify, 0);
    if (!g_found[0]) {
        HDESK d = OpenDesktopW(L"Default", 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_ENUMERATE);
        if (d) {
            EnumDesktopWindows(d, find_spotify, 0);
            CloseDesktop(d);
        } else if (!g_loggedDesk) {
            logf_("spotify: could not open the normal desktop (error %lu)", GetLastError());
            g_loggedDesk = TRUE;
        }
    }
    SpState sp;
    char artUrl[1024] = "", artistId[64] = "";
    WCHAR *sep = wcsstr(g_found, L" - ");
    if (sp_snapshot(&sp) && sp.song[0] && (sp.playing || sep)) {     /* connected: use Spotify's own data */
        lstrcpyW(g_song, sp.song); lstrcpyW(g_artist, sp.artist);
        lstrcpyA(artUrl, sp.artUrl); lstrcpyA(artistId, sp.artistId);
    } else if (sep) {
        *sep = 0;
        lstrcpynW(g_artist, g_found, 512);
        lstrcpynW(g_song, sep + 3, 512);
    } else g_song[0] = g_artist[0] = 0;
    if (lstrcmpW(oldSong, g_song) || lstrcmpW(oldArtist, g_artist)) {
        char a[600], s[600];
        WideCharToMultiByte(CP_UTF8, 0, g_artist, -1, a, 600, NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, g_song, -1, s, 600, NULL, NULL);
        if (g_song[0]) logf_("spotify: now playing \"%s\" by \"%s\"", s, a);
        else logf_(g_sawSpotify ? "spotify: open, nothing playing" : "spotify: desktop app not found");
        EnterCriticalSection(&g_artLock);
        LONG gen = ++g_artGen;
        free(g_art); g_art = NULL; free(g_artistPic); g_artistPic = NULL; g_artShownGen = -1;
        LeaveCriticalSection(&g_artLock);
        if (g_song[0]) {
            ArtJob *job = (ArtJob *)calloc(1, sizeof(ArtJob));
            if (job) {
                job->gen = gen;
                lstrcpyW(job->artist, g_artist); lstrcpyW(job->song, g_song);
                lstrcpyA(job->artUrl, artUrl); lstrcpyA(job->artistId, artistId);
                HANDLE t = CreateThread(NULL, 0, art_worker, job, 0, NULL);
                if (t) CloseHandle(t); else free(job);
            }
        }
    }
}

/* ---------- drawing ---------- */
static HFONT make_font(int px, int weight) {
    return CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}
/* Draw centred text starting at y, wrapping onto at most maxLines lines. Returns the height used. */
static int text_at(HFONT f, COLORREF c, const WCHAR *s, int y, int maxLines) {
    int bw = g_main.right - g_main.left;
    int margin = g_lay.portrait ? bw / 14 : bw / 10;
    RECT r = { g_main.left + margin, y, g_main.right - margin, y };
    SelectObject(g_memdc, f);
    TEXTMETRICW tm; GetTextMetricsW(g_memdc, &tm);
    int lineH = tm.tmHeight;
    UINT fl = DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
    if (maxLines > 1) {
        RECT m = r;
        DrawTextW(g_memdc, s, -1, &m, fl | DT_WORDBREAK | DT_CALCRECT);
        int hgt = m.bottom - m.top;
        if (hgt > lineH * maxLines) hgt = lineH * maxLines;
        r.bottom = y + hgt;
        fl |= DT_WORDBREAK | DT_EDITCONTROL;
    } else {
        r.bottom = y + lineH;
        fl |= DT_SINGLELINE;
    }
    SetTextColor(g_memdc, c);
    DrawTextW(g_memdc, s, -1, &r, fl);
    return r.bottom - r.top;
}
static void render(void) {
    int bw = g_main.right - g_main.left, bh = g_main.bottom - g_main.top;
    EnterCriticalSection(&g_artLock);
    BOOL ready = g_song[0] && g_artShownGen == g_artGen;
    const uint32_t *pic = NULL;
    if (ready && g_art && g_artistPic) {
        /* album cover and artist photo take turns: 10 s each, 1 s crossfade */
        DWORD ms = (GetTickCount() - g_artTick) % 20000;
        const uint32_t *from = ms < 10000 ? g_art : g_artistPic, *to = ms < 10000 ? g_artistPic : g_art;
        DWORD in = ms % 10000;
        if (in < 9000) pic = from;
        else {
            float k = (in - 9000) / 1000.0f;
            k = k * k * (3 - 2 * k);                       /* ease in and out */
            int ik = (int)(k * 256), n = g_artSize * g_artSize;
            if (!g_mix) g_mix = (uint32_t *)malloc((size_t)n * 4);
            if (g_mix) {
                for (int i = 0; i < n; i++) {
                    uint32_t p = from[i], q = to[i];
                    uint32_t rb = ((p & 0xFF00FF) * (256 - ik) + (q & 0xFF00FF) * ik) >> 8 & 0xFF00FF;
                    uint32_t gg = ((p & 0x00FF00) * (256 - ik) + (q & 0x00FF00) * ik) >> 8 & 0x00FF00;
                    g_mix[i] = rb | gg;
                }
                pic = g_mix;
            } else pic = from;
        }
    } else if (ready) pic = g_art ? g_art : g_artistPic;
    BOOL haveArt = pic != NULL;
    const Layout *L = haveArt ? &g_layArt : &g_lay;
    np_compose(&g, g_bits, g_main.left, g_main.top, bw, bh, L->barBase, L->barWidth, L->barHeight);
    if (haveArt) np_draw_image(&g, g_bits, pic, g_artSize, g_artSize, g_artX, g_artY, g_artSize * 0.03f);
    LeaveCriticalSection(&g_artLock);
    if (g_preview) {
        np_draw_emblem(&g, g_bits, g_embSmX, g_embSmY, g_embSmR, 0.6f, g_logoSmall, g_logoSmallSize);
        return;
    }
    if (!g_song[0])
        np_draw_emblem(&g, g_bits, g_embBigX, g_embBigY, g_embBigR, 0.9f, g_logoBig, g_logoBigSize);
    GdiFlush();
    SetBkMode(g_memdc, TRANSPARENT);
    int unit = bw < bh ? bw : bh;
    int y = g_main.top + (int)(bh * L->textTop);
    SYSTEMTIME st; GetLocalTime(&st);
    WCHAR tbuf[64], dbuf[128];
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, NULL, tbuf, 64);
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, &st, NULL, dbuf, 128);
    if (g_song[0]) {
        if (g_lay.portrait) {   /* clock at the top of a tall screen: small above the art, big without it */
            if (haveArt) text_at(g_fSmall, RGB(150, 150, 150), tbuf, g_main.top + bh / 40, 1);
            else text_at(g_fTopClock, RGB(150, 150, 150), tbuf, g_main.top + bh / 12, 1);
        }
        SpState sp;
        BOOL live = sp_snapshot(&sp) && sp.song[0] && !lstrcmpW(sp.song, g_song);
        y += text_at(g_fSmall, RGB(29, 185, 84), live && !sp.playing ? L"PAUSED" : L"NOW PLAYING", y, 1) + unit / 60;
        y += text_at(g_fTitle, RGB(255, 255, 255), g_song, y, g_lay.portrait ? 2 : 1) + unit / 80;
        y += text_at(g_fArtist, RGB(179, 179, 179), g_artist, y, g_lay.portrait ? 2 : 1);
        int limit = g_main.top + (int)(bh * 0.975f);
        if (live && sp.duration > 0) {
            /* progress bar with times: position moves smoothly between Spotify updates */
            int pos = sp.progress + (sp.playing ? (int)(GetTickCount() - sp.tick) : 0);
            if (pos > sp.duration) pos = sp.duration;
            if (pos < 0) pos = 0;
            y += unit / 30;
            int barW = (int)(bw * (g_lay.portrait ? 0.72f : 0.42f)), barX = g_main.left + (bw - barW) / 2;
            int barH = unit / 160 + 3;
            GdiFlush();
            np_draw_progress(&g, g_bits, barX, y, barW, barH, (float)pos / sp.duration);
            y += barH + unit / 90;
            WCHAR t1[16], t2[16];
            wsprintfW(t1, L"%d:%02d", pos / 60000, pos / 1000 % 60);
            wsprintfW(t2, L"%d:%02d", sp.duration / 60000, sp.duration / 1000 % 60);
            SelectObject(g_memdc, g_fTime);
            SetTextColor(g_memdc, RGB(150, 150, 150));
            TEXTMETRICW tm; GetTextMetricsW(g_memdc, &tm);
            RECT r1 = { barX, y, barX + barW, y + tm.tmHeight };
            DrawTextW(g_memdc, t1, -1, &r1, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            DrawTextW(g_memdc, t2, -1, &r1, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
            y += tm.tmHeight;
        }
        if (live && sp.nNext > 0) {
            /* up next: one or two songs, as space allows */
            y += unit / 22;
            SelectObject(g_memdc, g_fNext);
            TEXTMETRICW tm; GetTextMetricsW(g_memdc, &tm);
            int lab = text_at(g_fSmall, RGB(29, 185, 84), L"UP NEXT", y, 1);
            if (y + lab + tm.tmHeight < limit) {
                y += lab + unit / 120;
                for (int i = 0; i < sp.nNext && y + tm.tmHeight < limit; i++) {
                    WCHAR line[1100];
                    wsprintfW(line, L"%s  \x00B7  %s", sp.next[i], sp.nextArtist[i]);
                    y += text_at(g_fNext, i == 0 ? RGB(220, 220, 220) : RGB(140, 140, 140), line, y, 1) + unit / 150;
                }
            }
        }
        /* small emblem at the bottom, when there's room for it */
        if (y + g_embSmR * 2.4f < g_embSmY + g_embSmR) {
            GdiFlush();
            np_draw_emblem(&g, g_bits, g_embSmX, g_embSmY, g_embSmR, 0.6f, g_logoSmall, g_logoSmallSize);
        }
    } else {
        y += text_at(g_fClock, RGB(255, 255, 255), tbuf, y, 1);
        text_at(g_fArtist, RGB(179, 179, 179), dbuf, y, 2);
    }
    GdiFlush();
}

static void create_buffer(HWND hwnd, int w, int h) {
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(hwnd);
    g_dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&g_bits, NULL, 0);
    g_memdc = CreateCompatibleDC(dc);
    SelectObject(g_memdc, g_dib);
    ReleaseDC(hwnd, dc);
    srand(GetTickCount());
    np_init(&g, w, h);
    int bw = g_main.right - g_main.left, bh = g_main.bottom - g_main.top;
    g_lay.portrait = g_layArt.portrait = bh > bw;
    if (g_lay.portrait) {
        g_lay    = (Layout){ 1, 0.60f, 0.86f, 0.17f, 0.64f };
        g_layArt = (Layout){ 1, 0.615f, 0.86f, 0.145f, 0.645f };
        g_artSize = (int)(bw * 0.66f);
        g_artY = g_main.top + (int)(bh * 0.07f);
        g_fTitle    = make_font(bw / 12, FW_BOLD);
        g_fArtist   = make_font(bw / 20, FW_NORMAL);
        g_fSmall    = make_font(bw / 34, FW_BOLD);
        g_fClock    = make_font(bw / 5,  FW_SEMIBOLD);
        g_fTopClock = make_font(bw / 9,  FW_SEMIBOLD);
        g_fNext     = make_font(bw / 27, FW_NORMAL);
        g_fTime     = make_font(bw / 40, FW_NORMAL);
    } else {
        g_lay    = (Layout){ 0, 0.70f, 0.46f, 0.20f, 0.745f };
        g_layArt = (Layout){ 0, 0.70f, 0.46f, 0.14f, 0.745f };
        g_artSize = (int)(bh * 0.40f);
        g_artY = g_main.top + (int)(bh * 0.10f);
        g_fTitle    = make_font(bh / 17, FW_BOLD);
        g_fArtist   = make_font(bh / 30, FW_NORMAL);
        g_fSmall    = make_font(bh / 55, FW_BOLD);
        g_fClock    = make_font(bh / 10, FW_SEMIBOLD);
        g_fTopClock = make_font(bh / 20, FW_SEMIBOLD);
        g_fNext     = make_font(bh / 42, FW_NORMAL);
        g_fTime     = make_font(bh / 60, FW_NORMAL);
    }
    g_artX = g_main.left + (bw - g_artSize) / 2;
    float cxm = g_main.left + bw / 2.0f;
    if (g_lay.portrait) {
        g_embBigX = cxm; g_embBigY = g_main.top + bh * 0.30f; g_embBigR = bw * 0.19f;
        g_embSmX = cxm;  g_embSmY = g_main.top + bh * 0.955f; g_embSmR = bw * 0.032f;
    } else {
        g_embBigX = cxm; g_embBigY = g_main.top + bh * 0.33f; g_embBigR = bh * 0.15f;
        g_embSmX = cxm;  g_embSmY = g_main.top + bh * 0.95f;  g_embSmR = bh * 0.025f;
    }
    if (g_preview) { g_embSmX = cxm; g_embSmY = g_main.top + bh * 0.30f; g_embSmR = bh * 0.14f; }
    if (!g_preview) logo_open((int)(g_embBigR * 2), (int)(g_embSmR * 2));
    logf_("screen %dx%d, %s layout", bw, bh, g_lay.portrait ? "portrait" : "landscape");
}

static void quit_saver(HWND hwnd) { if (!g_preview) DestroyWindow(hwnd); }

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        RECT rc; GetClientRect(hwnd, &rc);
        if (rc.right < 1) rc.right = 1;
        if (rc.bottom < 1) rc.bottom = 1;
        if (g_preview) g_main = rc;
        else {   /* primary monitor sits at screen (0,0); window starts at the virtual-screen origin */
            int ox = -GetSystemMetrics(SM_XVIRTUALSCREEN), oy = -GetSystemMetrics(SM_YVIRTUALSCREEN);
            SetRect(&g_main, ox, oy, ox + GetSystemMetrics(SM_CXSCREEN), oy + GetSystemMetrics(SM_CYSCREEN));
        }
        create_buffer(hwnd, rc.right, rc.bottom);
        capture_open();
        if (!g_preview) update_song();
        SetTimer(hwnd, 1, 16, NULL);
        if (!g_preview) SetTimer(hwnd, 2, 1000, NULL);
        g_startTick = g_peakLogTick = GetTickCount();
        return 0;
    }
    case WM_TIMER:
        if (wp == 2) { update_song(); return 0; }
        const float *bands = spectrum();
        np_step(&g, meter_peak(), bands);
        render();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps);
        BitBlt(dc, 0, 0, g.w, g.h, g_memdc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR:
        if (!g_preview) { SetCursor(NULL); return TRUE; }
        break;
    case WM_MOUSEMOVE:
        if (!g_preview) {
            POINT pt; GetCursorPos(&pt);
            if (!g_haveStart) { g_start = pt; g_haveStart = TRUE; }
            else if (abs(pt.x - g_start.x) > 8 || abs(pt.y - g_start.y) > 8) quit_saver(hwnd);
        }
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_MOUSEWHEEL:
        if (GetTickCount() - g_startTick > 500) quit_saver(hwnd);
        return 0;
    case WM_ACTIVATEAPP:
        if (!wp && !g_preview) quit_saver(hwnd);
        break;
    case WM_SYSCOMMAND:
        if (!g_preview && (wp == SC_SCREENSAVE || wp == SC_CLOSE)) return 0;
        break;
    case WM_DESTROY:
        KillTimer(hwnd, 1); KillTimer(hwnd, 2);
        capture_close();
        logf_("closed");
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show) {
    (void)hp; (void)show;
    char mode = 'c'; HWND parent = NULL;
    const char *s = cmd;
    while (*s == ' ' || *s == '"') s++;
    if (*s == '/' || *s == '-') {
        mode = (char)tolower((unsigned char)s[1]);
        s += 2;
        while (*s == ' ' || *s == ':') s++;
        if (*s) parent = (HWND)(UINT_PTR)_strtoui64(s, NULL, 10);
    }
    if (mode == 'c') {
        sp_load();
        settings_window(hi, parent);
        return 0;
    }
    if (0) {
        MessageBoxA(parent,
            "Now Playing screensaver\n\n"
            "- Shows the song playing in the Spotify desktop app, with album art\n"
            "  (looked up online in the iTunes catalogue)\n"
            "- The equalizer shows the bass, mids and treble of what your speakers play\n"
            "- Put a logo.png next to this file to show your own logo\n"
            "- Shows the time and date when nothing is playing\n\n"
            "If something doesn't work, look at NowPlaying.log in your Temp folder\n"
            "(type %TEMP% in the File Explorer address bar).",
            "Now Playing", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    SetProcessDPIAware();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitializeCriticalSection(&g_artLock);
    if (mode == 's') { log_open(); sp_start(); }

    WNDCLASSA wc = {0};
    wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "NowPlayingSaver";
    RegisterClassA(&wc);

    HWND hwnd;
    if (mode == 'p' && parent) {
        g_preview = TRUE;
        RECT rc; GetClientRect(parent, &rc);
        hwnd = CreateWindowExA(0, wc.lpszClassName, "Now Playing", WS_CHILD | WS_VISIBLE,
                               0, 0, rc.right, rc.bottom, parent, NULL, hi, NULL);
    } else if (mode == 's') {
        int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        hwnd = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "Now Playing", WS_POPUP | WS_VISIBLE,
                               x, y, w, h, NULL, NULL, hi, NULL);
        SetForegroundWindow(hwnd);
    } else return 0;
    if (!hwnd) return 1;

    MSG m;
    while (GetMessage(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessage(&m); }
    /* exit right away: a running art download must not keep the screensaver alive */
    ExitProcess(0);
}
