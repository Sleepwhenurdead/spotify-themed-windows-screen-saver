/* Hush - a calm Spotify controller for Windows, made for a portrait jukebox screen.
 *
 * Music keeps playing in the Spotify app (minimized in the background);
 * Hush shows what's playing and lets you play, skip, search and pick playlists
 * through the Spotify Web API. Playback control needs Spotify Premium.
 *
 *   hush.exe              full screen on the main monitor
 *   hush.exe --windowed   a normal window (F11 switches too)
 *
 * Log: %TEMP%\Hush.log
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <initguid.h>
#include <wincodec.h>
#include <winhttp.h>
#include <shellapi.h>
#include <commctrl.h>
#include <wchar.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <math.h>

/* ---------- log ---------- */
static FILE *g_log;
static CRITICAL_SECTION g_logLock;
static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logLock);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "%02d:%02d:%02d  ", st.wHour, st.wMinute, st.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logLock);
}

/* ---------- Spotify connection (shared with the screensaver) ---------- */
#define SP_REGKEY L"Software\\HushPlayer"
#define SP_SCOPES "user-read-playback-state user-read-currently-playing user-modify-playback-state " \
                  "playlist-read-private playlist-read-collaborative"
#define SP_APP_NAME "Hush"
#define SP_CFG_HEADLINE L"Connect Hush to your Spotify account"
#define SP_CFG_CONNECTED "Close this window to start using Hush."
#define SP_CFG_OFFLINE L"Status: not connected."
#define SP_CFG_DISCONNECTED L"Disconnected. Connect again to use Hush."
#include "../spotify.h"

/* ================= colours and sizes ================= */
#define C_TEXT    0xF2F2F2
#define C_DIM     0x9A9E9C
#define C_FAINT   0x5C605E
#define C_ACCENT  0x35D07F      /* soft mint */
#define C_CARD    0x1C201E
#define C_LINE    0x2A2E2C

static HWND g_wnd, g_edit;
static HBITMAP g_dib; static HDC g_mem; static uint32_t *g_px;
static int W, H;                 /* client size */
static float U;                  /* layout unit: 1.0 on a 1080-wide portrait screen */
static BOOL g_full = TRUE;
static WINDOWPLACEMENT g_wp = { sizeof(WINDOWPLACEMENT) };
static HFONT f_title, f_big, f_body, f_small, f_tab, f_head, f_edit;
static int g_fontsFor;           /* width the fonts were made for */

/* ================= pixel drawing ================= */
static inline uint32_t mix(uint32_t d, uint32_t c, float a) {
    if (a <= 0) return d;
    if (a >= 1) return c & 0xFFFFFF;
    int ia = (int)(a * 256);
    uint32_t rb = ((d & 0xFF00FF) * (256 - ia) + (c & 0xFF00FF) * ia) >> 8 & 0xFF00FF;
    uint32_t g = ((d & 0x00FF00) * (256 - ia) + (c & 0x00FF00) * ia) >> 8 & 0x00FF00;
    return rb | g;
}
static inline void put(int x, int y, uint32_t c, float a) {
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    g_px[y * W + x] = mix(g_px[y * W + x], c, a);
}
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float sd_rrect(float px, float py, float x, float y, float w, float h, float r) {
    float qx = fabsf(px - (x + w / 2)) - (w / 2 - r), qy = fabsf(py - (y + h / 2)) - (h / 2 - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}
static void fill_rrect(float x, float y, float w, float h, float r, uint32_t c, float a) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int j = (int)floorf(y) - 1; j <= (int)ceilf(y + h) + 1; j++)
        for (int i = (int)floorf(x) - 1; i <= (int)ceilf(x + w) + 1; i++)
            put(i, j, c, a * clampf(0.5f - sd_rrect(i + 0.5f, j + 0.5f, x, y, w, h, r), 0, 1));
}
static void fill_circle(float cx, float cy, float r, uint32_t c, float a) { fill_rrect(cx - r, cy - r, 2 * r, 2 * r, r, c, a); }
static void ring(float cx, float cy, float r, float t, uint32_t c, float a) {
    for (int j = (int)(cy - r - t) - 1; j <= (int)(cy + r + t) + 1; j++)
        for (int i = (int)(cx - r - t) - 1; i <= (int)(cx + r + t) + 1; i++) {
            float d = fabsf(hypotf(i + 0.5f - cx, j + 0.5f - cy) - r) - t / 2;
            put(i, j, c, a * clampf(0.5f - d, 0, 1));
        }
}
/* thick line with round ends */
static void seg(float ax, float ay, float bx, float by, float t, uint32_t c, float a) {
    float r = t / 2;
    int x0 = (int)(fminf(ax, bx) - r) - 1, x1 = (int)(fmaxf(ax, bx) + r) + 1;
    int y0 = (int)(fminf(ay, by) - r) - 1, y1 = (int)(fmaxf(ay, by) + r) + 1;
    float dx = bx - ax, dy = by - ay, ll = dx * dx + dy * dy;
    for (int j = y0; j <= y1; j++)
        for (int i = x0; i <= x1; i++) {
            float px = i + 0.5f - ax, py = j + 0.5f - ay;
            float h = ll > 0 ? clampf((px * dx + py * dy) / ll, 0, 1) : 0;
            float d = hypotf(px - dx * h, py - dy * h) - r;
            put(i, j, c, a * clampf(0.5f - d, 0, 1));
        }
}
/* filled triangle, anti-aliased */
static void tri(float ax, float ay, float bx, float by, float cx, float cy, uint32_t c, float a) {
    int x0 = (int)fminf(ax, fminf(bx, cx)) - 1, x1 = (int)fmaxf(ax, fmaxf(bx, cx)) + 1;
    int y0 = (int)fminf(ay, fminf(by, cy)) - 1, y1 = (int)fmaxf(ay, fmaxf(by, cy)) + 1;
    float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    float s = area < 0 ? -1.0f : 1.0f;
    float ex[3] = { bx - ax, cx - bx, ax - cx }, ey[3] = { by - ay, cy - by, ay - cy };
    float vx[3] = { ax, bx, cx }, vy[3] = { ay, by, cy };
    for (int j = y0; j <= y1; j++)
        for (int i = x0; i <= x1; i++) {
            float px = i + 0.5f, py = j + 0.5f, m = 1e9f;
            for (int k = 0; k < 3; k++) {          /* signed distance to each edge, inside positive */
                float len = hypotf(ex[k], ey[k]);
                float d = s * (ex[k] * (py - vy[k]) - ey[k] * (px - vx[k])) / len;
                if (d < m) m = d;
            }
            put(i, j, c, a * clampf(m + 0.5f, 0, 1));
        }
}
/* image (BGRA, iw x iw) at x,y with rounded corners */
static void image(const uint32_t *img, int iw, float x, float y, float r, float a) {
    for (int j = 0; j < iw; j++) {
        int yy = (int)y + j; if (yy < 0 || yy >= H) continue;
        for (int i = 0; i < iw; i++) {
            int xx = (int)x + i; if (xx < 0 || xx >= W) continue;
            float cov = clampf(0.5f - sd_rrect(i + 0.5f, j + 0.5f, 0, 0, (float)iw, (float)iw, r), 0, 1);
            if (cov > 0) g_px[yy * W + xx] = mix(g_px[yy * W + xx], img[j * iw + i], cov * a);
        }
    }
}

/* ================= icons ================= */
static void ic_play(float cx, float cy, float s, uint32_t c) { tri(cx - s * 0.32f, cy - s * 0.42f, cx - s * 0.32f, cy + s * 0.42f, cx + s * 0.45f, cy, c, 1); }
static void ic_pause(float cx, float cy, float s, uint32_t c) {
    fill_rrect(cx - s * 0.36f, cy - s * 0.42f, s * 0.24f, s * 0.84f, s * 0.06f, c, 1);
    fill_rrect(cx + s * 0.12f, cy - s * 0.42f, s * 0.24f, s * 0.84f, s * 0.06f, c, 1);
}
static void ic_next(float cx, float cy, float s, uint32_t c, int dir) {
    float d = (float)dir;
    tri(cx - d * s * 0.38f, cy - s * 0.38f, cx - d * s * 0.38f, cy + s * 0.38f, cx + d * s * 0.22f, cy, c, 1);
    fill_rrect(cx + (dir > 0 ? s * 0.22f : -s * 0.34f), cy - s * 0.38f, s * 0.12f, s * 0.76f, s * 0.04f, c, 1);
}
static void ic_shuffle(float cx, float cy, float s, uint32_t c) {
    float t = s * 0.09f;
    seg(cx - s * 0.45f, cy - s * 0.3f, cx + s * 0.3f, cy + s * 0.3f, t, c, 1);
    seg(cx - s * 0.45f, cy + s * 0.3f, cx + s * 0.3f, cy - s * 0.3f, t, c, 1);
    tri(cx + s * 0.22f, cy - s * 0.45f, cx + s * 0.5f, cy - s * 0.3f, cx + s * 0.22f, cy - s * 0.12f, c, 1);
    tri(cx + s * 0.22f, cy + s * 0.12f, cx + s * 0.5f, cy + s * 0.3f, cx + s * 0.22f, cy + s * 0.45f, c, 1);
}
static void ic_repeat(float cx, float cy, float s, uint32_t c, int one) {
    float t = s * 0.09f;
    seg(cx - s * 0.42f, cy + s * 0.05f, cx - s * 0.42f, cy - s * 0.18f, t, c, 1);
    seg(cx - s * 0.42f, cy - s * 0.25f, cx + s * 0.25f, cy - s * 0.25f, t, c, 1);
    tri(cx + s * 0.2f, cy - s * 0.42f, cx + s * 0.45f, cy - s * 0.25f, cx + s * 0.2f, cy - s * 0.08f, c, 1);
    seg(cx + s * 0.42f, cy - s * 0.05f, cx + s * 0.42f, cy + s * 0.18f, t, c, 1);
    seg(cx + s * 0.42f, cy + s * 0.25f, cx - s * 0.25f, cy + s * 0.25f, t, c, 1);
    tri(cx - s * 0.2f, cy + s * 0.42f, cx - s * 0.45f, cy + s * 0.25f, cx - s * 0.2f, cy + s * 0.08f, c, 1);
    if (one) { fill_circle(cx, cy, s * 0.16f, c, 1); }
}
static void ic_search(float cx, float cy, float s, uint32_t c) {
    ring(cx - s * 0.08f, cy - s * 0.08f, s * 0.28f, s * 0.1f, c, 1);
    seg(cx + s * 0.14f, cy + s * 0.14f, cx + s * 0.4f, cy + s * 0.4f, s * 0.12f, c, 1);
}
static void ic_list(float cx, float cy, float s, uint32_t c) {
    for (int k = -1; k <= 1; k++) seg(cx - s * 0.38f, cy + k * s * 0.28f, cx + s * 0.38f, cy + k * s * 0.28f, s * 0.1f, c, 1);
}
static void ic_disc(float cx, float cy, float s, uint32_t c) {
    ring(cx, cy, s * 0.36f, s * 0.1f, c, 1);
    fill_circle(cx, cy, s * 0.1f, c, 1);
}
static void ic_plus(float cx, float cy, float s, uint32_t c) {
    seg(cx - s * 0.3f, cy, cx + s * 0.3f, cy, s * 0.1f, c, 1);
    seg(cx, cy - s * 0.3f, cx, cy + s * 0.3f, s * 0.1f, c, 1);
}
static void ic_speaker(float cx, float cy, float s, uint32_t c) {
    fill_rrect(cx - s * 0.45f, cy - s * 0.14f, s * 0.22f, s * 0.28f, s * 0.03f, c, 1);
    tri(cx - s * 0.3f, cy - s * 0.14f, cx - s * 0.02f, cy - s * 0.4f, cx - s * 0.02f, cy + s * 0.4f, c, 1);
    tri(cx - s * 0.3f, cy - s * 0.14f, cx - s * 0.02f, cy + s * 0.4f, cx - s * 0.3f, cy + s * 0.14f, c, 1);
    seg(cx + s * 0.14f, cy - s * 0.16f, cx + s * 0.2f, cy, s * 0.08f, c, 1);
    seg(cx + s * 0.2f, cy, cx + s * 0.14f, cy + s * 0.16f, s * 0.08f, c, 1);
    seg(cx + s * 0.3f, cy - s * 0.3f, cx + s * 0.4f, cy, s * 0.08f, c, 1);
    seg(cx + s * 0.4f, cy, cx + s * 0.3f, cy + s * 0.3f, s * 0.08f, c, 1);
}
static void ic_note(float cx, float cy, float s, uint32_t c) {     /* placeholder art */
    fill_circle(cx - s * 0.12f, cy + s * 0.22f, s * 0.16f, c, 1);
    seg(cx + s * 0.03f, cy + s * 0.22f, cx + s * 0.03f, cy - s * 0.36f, s * 0.08f, c, 1);
    seg(cx + s * 0.03f, cy - s * 0.36f, cx + s * 0.3f, cy - s * 0.22f, s * 0.08f, c, 1);
}

/* ================= text ================= */
static HFONT font(float px, int weight) {
    return CreateFontW(-(int)px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}
static void make_fonts(void) {
    if (g_fontsFor == W) return;
    HFONT *all[] = { &f_title, &f_big, &f_body, &f_small, &f_tab, &f_head, &f_edit };
    for (int i = 0; i < 7; i++) if (*all[i]) DeleteObject(*all[i]);
    f_title = font(58 * U, FW_BOLD);
    f_big   = font(38 * U, FW_NORMAL);
    f_body  = font(36 * U, FW_SEMIBOLD);
    f_small = font(29 * U, FW_NORMAL);
    f_tab   = font(26 * U, FW_SEMIBOLD);
    f_head  = font(30 * U, FW_BOLD);
    f_edit  = font(40 * U, FW_NORMAL);
    g_fontsFor = W;
    if (g_edit) SendMessageW(g_edit, WM_SETFONT, (WPARAM)f_edit, TRUE);
}
/* draw text in a box; flags: DT_LEFT/CENTER/RIGHT. Returns line height. */
static int text(const WCHAR *s, HFONT f, uint32_t col, int x, int y, int w, UINT flags) {
    SelectObject(g_mem, f);
    SetTextColor(g_mem, RGB(col >> 16 & 255, col >> 8 & 255, col & 255));
    TEXTMETRICW tm; GetTextMetricsW(g_mem, &tm);
    RECT r = { x, y, x + w, y + tm.tmHeight };
    DrawTextW(g_mem, s, -1, &r, flags | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    return tm.tmHeight;
}
static int text_wrap(const WCHAR *s, HFONT f, uint32_t col, int x, int y, int w, int maxLines) {
    SelectObject(g_mem, f);
    SetTextColor(g_mem, RGB(col >> 16 & 255, col >> 8 & 255, col & 255));
    TEXTMETRICW tm; GetTextMetricsW(g_mem, &tm);
    RECT m = { x, y, x + w, y };
    DrawTextW(g_mem, s, -1, &m, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    int h = m.bottom - m.top; if (h > tm.tmHeight * maxLines) h = tm.tmHeight * maxLines;
    RECT r = { x, y, x + w, y + h };
    DrawTextW(g_mem, s, -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS | DT_EDITCONTROL);
    return h;
}

/* ================= image cache ================= */
typedef struct { char url[300]; int size; uint32_t *px; int state; DWORD used; uint32_t avg; } Img;  /* state 0 empty 1 queued 2 ready 3 failed */
#define NIMG 160
static Img g_img[NIMG];
static CRITICAL_SECTION g_imgLock; static HANDLE g_imgWake;

static uint32_t *decode_sq(const char *data, DWORD len, int size) {
    IWICImagingFactory *f = NULL; IWICStream *st = NULL; IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *cv = NULL; IWICBitmapClipper *clip = NULL;
    IWICBitmapScaler *sc = NULL; uint32_t *px = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f);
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
    if (SUCCEEDED(hr)) { UINT m = w < h ? w : h; WICRect rc = { (INT)(w - m) / 2, (INT)(h - m) / 2, (INT)m, (INT)m };
                         hr = IWICBitmapClipper_Initialize(clip, (IWICBitmapSource *)cv, &rc); }
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateBitmapScaler(f, &sc);
    if (SUCCEEDED(hr)) hr = IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)clip, size, size, WICBitmapInterpolationModeFant);
    if (SUCCEEDED(hr) && (px = (uint32_t *)malloc((size_t)size * size * 4)) != NULL)
        if (FAILED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)sc, NULL, size * 4, size * size * 4, (BYTE *)px))) { free(px); px = NULL; }
    if (sc) IWICBitmapScaler_Release(sc);
    if (clip) IWICBitmapClipper_Release(clip);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (st) IWICStream_Release(st);
    if (f) IWICImagingFactory_Release(f);
    return px;
}
static DWORD WINAPI img_worker(LPVOID arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        WaitForSingleObject(g_imgWake, 1000);
        for (;;) {
            char url[300]; int size = 0, slot = -1;
            EnterCriticalSection(&g_imgLock);
            for (int i = 0; i < NIMG; i++) if (g_img[i].state == 1) { slot = i; lstrcpyA(url, g_img[i].url); size = g_img[i].size; break; }
            LeaveCriticalSection(&g_imgLock);
            if (slot < 0) break;
            char *data = NULL; DWORD len = 0; uint32_t *px = NULL;
            if (http_request(L"GET", url, NULL, NULL, &data, &len) == 200 && data) px = decode_sq(data, len, size);
            free(data);
            uint32_t avg = 0;
            if (px) {   /* average colour, for the background tint */
                uint64_t r = 0, g = 0, b = 0; int n = size * size;
                for (int i = 0; i < n; i++) { r += px[i] >> 16 & 255; g += px[i] >> 8 & 255; b += px[i] & 255; }
                avg = (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n);
            }
            EnterCriticalSection(&g_imgLock);
            if (g_img[slot].state == 1 && !strcmp(g_img[slot].url, url) && g_img[slot].size == size) {
                g_img[slot].px = px; px = NULL; g_img[slot].avg = avg;
                g_img[slot].state = g_img[slot].px ? 2 : 3;
            }
            LeaveCriticalSection(&g_imgLock);
            free(px);
            InvalidateRect(g_wnd, NULL, FALSE);
        }
    }
    return 0;
}
/* image for url at size px, or NULL while it loads. Call from the UI thread. */
static const uint32_t *img_get(const char *url, int size, uint32_t *avgOut) {
    if (!url || !url[0] || size < 4) return NULL;
    const uint32_t *res = NULL; int oldest = 0; DWORD now = GetTickCount();
    EnterCriticalSection(&g_imgLock);
    for (int i = 0; i < NIMG; i++) {
        if (g_img[i].state && g_img[i].size == size && !strcmp(g_img[i].url, url)) {
            g_img[i].used = now;
            if (g_img[i].state == 2) { res = g_img[i].px; if (avgOut) *avgOut = g_img[i].avg; }
            LeaveCriticalSection(&g_imgLock);
            return res;
        }
        if (!g_img[i].state || (g_img[oldest].state && now - g_img[i].used > now - g_img[oldest].used)) oldest = i;
    }
    Img *m = &g_img[oldest];
    free(m->px); memset(m, 0, sizeof(*m));
    lstrcpynA(m->url, url, sizeof(m->url)); m->size = size; m->state = 1; m->used = now;
    LeaveCriticalSection(&g_imgLock);
    SetEvent(g_imgWake);
    return NULL;
}

/* ================= state from Spotify ================= */
typedef struct { WCHAR name[256], sub[256]; char uri[128], ctx[128], img[300]; } Row;
typedef struct {
    BOOL ok, playing, shuffle, haveDevice, premiumNeeded;
    int repeat;                      /* 0 off, 1 context, 2 track */
    int progress, duration, volume;
    DWORD tick;
    WCHAR song[512], artist[512], device[128];
    char img[300], trackUri[128];
} Player;
static CRITICAL_SECTION g_stLock;
static Player g_pl;
static Row *g_lists; static int g_nLists; static BOOL g_listsLoaded, g_listsLoading;
static Row g_tracks[20], g_albums[12]; static int g_nTracks, g_nAlbums; static BOOL g_searching;
static WCHAR g_searchedFor[256];
static WCHAR g_toast[256]; static DWORD g_toastUntil;
static BOOL g_connected;

static void toast(const WCHAR *msg) {
    EnterCriticalSection(&g_stLock);
    lstrcpynW(g_toast, msg, 256); g_toastUntil = GetTickCount() + 2800;
    LeaveCriticalSection(&g_stLock);
    InvalidateRect(g_wnd, NULL, FALSE);
}
static const char *img_pick(JNode *images, int want) {   /* smallest image at least `want` px, else the biggest */
    const char *best = "", *biggest = ""; int bestW = 1 << 30, bigW = 0;
    for (JNode *i = images && images->type == 'a' ? images->child : NULL; i; i = i->next) {
        int w = (int)jnum(jget(i, "width")); const char *u = jstr(jget(i, "url"));
        if (!w) w = 640;
        if (w >= want && w < bestW) { bestW = w; best = u; }
        if (w > bigW) { bigW = w; biggest = u; }
    }
    return best[0] ? best : biggest;
}

/* ---- commands, run on a worker thread so the screen never freezes ---- */
enum { CMD_PLAY_CTX, CMD_PLAY_TRACK, CMD_TOGGLE, CMD_NEXT, CMD_PREV, CMD_SEEK, CMD_VOLUME, CMD_SHUFFLE, CMD_REPEAT,
       CMD_QUEUE, CMD_LISTS, CMD_SEARCH };
typedef struct { int type, n; char a[160], b[160]; WCHAR q[256]; } Cmd;
#define NCMD 32
static Cmd g_cmd[NCMD]; static int g_cmdHead, g_cmdTail;
static CRITICAL_SECTION g_cmdLock; static HANDLE g_cmdWake, g_pollNow;

static void cmd(int type, int n, const char *a, const char *b, const WCHAR *q) {
    EnterCriticalSection(&g_cmdLock);
    /* volume and seek: only the latest one matters while dragging */
    if (type == CMD_VOLUME || type == CMD_SEEK)
        for (int i = g_cmdHead; i != g_cmdTail; i = (i + 1) % NCMD) if (g_cmd[i].type == type) g_cmd[i].type = -1;
    int next = (g_cmdTail + 1) % NCMD;
    if (next != g_cmdHead) {
        Cmd *c = &g_cmd[g_cmdTail]; memset(c, 0, sizeof(*c));
        c->type = type; c->n = n;
        if (a) lstrcpynA(c->a, a, sizeof(c->a));
        if (b) lstrcpynA(c->b, b, sizeof(c->b));
        if (q) lstrcpynW(c->q, q, 256);
        g_cmdTail = next;
    }
    LeaveCriticalSection(&g_cmdLock);
    SetEvent(g_cmdWake);
}

static char g_deviceId[128];
/* Make sure a Spotify app is ready to play: open Spotify on this PC if needed. */
static BOOL ensure_device(void) {
    for (int attempt = 0; attempt < 12; attempt++) {
        JNode *j = NULL;
        if (sp_get("/v1/me/player/devices", &j) == 200 && j) {
            JNode *pick = NULL, *list = jget(j, "devices");
            WCHAR cn[64]; DWORD n = 64; char me[128] = "";
            if (GetComputerNameW(cn, &n)) WideCharToMultiByte(CP_UTF8, 0, cn, -1, me, 128, NULL, NULL);
            for (JNode *d = list ? list->child : NULL; d; d = d->next) if (jget(d, "is_active") && jget(d, "is_active")->type == 't') pick = d;
            for (JNode *d = list ? list->child : NULL; d && !pick; d = d->next) if (!lstrcmpiA(jstr(jget(d, "name")), me)) pick = d;
            for (JNode *d = list ? list->child : NULL; d && !pick; d = d->next) if (!lstrcmpiA(jstr(jget(d, "type")), "Computer")) pick = d;
            if (!pick && list) pick = list->child;
            if (pick) {
                lstrcpynA(g_deviceId, jstr(jget(pick, "id")), sizeof(g_deviceId));
                BOOL active = jget(pick, "is_active") && jget(pick, "is_active")->type == 't';
                j_free(j);
                if (!active) {
                    char body[256]; wsprintfA(body, "{\"device_ids\":[\"%s\"],\"play\":false}", g_deviceId);
                    sp_call(L"PUT", "/v1/me/player", body, NULL);
                    Sleep(600);
                }
                return TRUE;
            }
        }
        j_free(j);
        if (attempt == 0) {
            logf_("no Spotify device found, opening the Spotify app");
            toast(L"Opening Spotify...");
            ShellExecuteW(NULL, L"open", L"spotify:", NULL, NULL, SW_SHOWMINNOACTIVE);
        }
        Sleep(1500);
    }
    toast(L"Spotify isn't open on any device. Open the Spotify app first.");
    return FALSE;
}

/* send a playback command; on "no active device" open Spotify and try once more */
static int player_call(const WCHAR *method, const char *path, const char *body) {
    int st = sp_call(method, path, body, NULL);
    if (st == 404 && ensure_device()) {
        char p2[600];
        wsprintfA(p2, "%s%sdevice_id=%s", path, strchr(path, '?') ? "&" : "?", g_deviceId);
        st = sp_call(method, p2, body, NULL);
    }
    if (st == 403) { toast(L"Controlling playback needs Spotify Premium."); EnterCriticalSection(&g_stLock); g_pl.premiumNeeded = TRUE; LeaveCriticalSection(&g_stLock); }
    else if (st >= 400) logf_("command %s failed (HTTP %d)", path, st);
    return st;
}

static void row_from_track(Row *r, JNode *t) {
    memset(r, 0, sizeof(*r));
    u8_to_w(jstr(jget(t, "name")), r->name, 256);
    sp_artists(jget(t, "artists"), r->sub, 256);
    lstrcpynA(r->uri, jstr(jget(t, "uri")), sizeof(r->uri));
    JNode *al = jget(t, "album");
    lstrcpynA(r->ctx, jstr(jget(al, "uri")), sizeof(r->ctx));
    lstrcpynA(r->img, img_pick(jget(al, "images"), 120), sizeof(r->img));
}

static void load_playlists(void) {
    Row *rows = NULL; int n = 0, cap = 0;
    char path[300] = "/v1/me/playlists?limit=50";
    for (int page = 0; page < 6 && path[0]; page++) {
        JNode *j = NULL;
        if (sp_get(path, &j) != 200 || !j) { j_free(j); break; }
        for (JNode *p = jget(j, "items") ? jget(j, "items")->child : NULL; p; p = p->next) {
            if (p->type != 'o') continue;
            if (n == cap) { cap = cap ? cap * 2 : 64; Row *nr = (Row *)realloc(rows, cap * sizeof(Row)); if (!nr) break; rows = nr; }
            Row *r = &rows[n++]; memset(r, 0, sizeof(*r));
            u8_to_w(jstr(jget(p, "name")), r->name, 256);
            int count = (int)jnum(jget(jget(p, "tracks"), "total"));
            WCHAR owner[128]; u8_to_w(jstr(jget(jget(p, "owner"), "display_name")), owner, 128);
            if (owner[0]) wsprintfW(r->sub, L"%d songs  \x00B7  %s", count, owner); else wsprintfW(r->sub, L"%d songs", count);
            lstrcpynA(r->uri, jstr(jget(p, "uri")), sizeof(r->uri));
            lstrcpynA(r->img, img_pick(jget(p, "images"), 120), sizeof(r->img));
        }
        const char *nx = jstr(jget(j, "next"));
        path[0] = 0;
        if (!strncmp(nx, "https://api.spotify.com", 23)) lstrcpynA(path, nx + 23, sizeof(path));
        j_free(j);
    }
    EnterCriticalSection(&g_stLock);
    free(g_lists); g_lists = rows; g_nLists = n; g_listsLoaded = TRUE; g_listsLoading = FALSE;
    LeaveCriticalSection(&g_stLock);
    logf_("playlists: %d", n);
}

static void do_search(const WCHAR *q) {
    char u8[600] = ""; WideCharToMultiByte(CP_UTF8, 0, q, -1, u8, sizeof(u8), NULL, NULL);
    char path[1500] = "/v1/search?type=track,album&limit=10&q=";
    form_enc(path, sizeof(path), u8);
    JNode *j = NULL;
    int st = sp_get(path, &j);
    Row tr[20], al[12]; int nt = 0, na = 0;
    if (st == 200 && j) {
        for (JNode *t = jget(jget(j, "tracks"), "items") ? jget(jget(j, "tracks"), "items")->child : NULL; t && nt < 10; t = t->next)
            if (t->type == 'o') row_from_track(&tr[nt++], t);
        for (JNode *a = jget(jget(j, "albums"), "items") ? jget(jget(j, "albums"), "items")->child : NULL; a && na < 10; a = a->next) {
            if (a->type != 'o') continue;
            Row *r = &al[na++]; memset(r, 0, sizeof(*r));
            u8_to_w(jstr(jget(a, "name")), r->name, 256);
            sp_artists(jget(a, "artists"), r->sub, 256);
            lstrcpynA(r->uri, jstr(jget(a, "uri")), sizeof(r->uri));
            lstrcpynA(r->img, img_pick(jget(a, "images"), 120), sizeof(r->img));
        }
    } else logf_("search failed (HTTP %d)", st);
    j_free(j);
    EnterCriticalSection(&g_stLock);
    memcpy(g_tracks, tr, sizeof(Row) * nt); g_nTracks = nt;
    memcpy(g_albums, al, sizeof(Row) * na); g_nAlbums = na;
    lstrcpynW(g_searchedFor, q, 256); g_searching = FALSE;
    LeaveCriticalSection(&g_stLock);
}

static DWORD WINAPI cmd_worker(LPVOID arg) {
    (void)arg;
    for (;;) {
        WaitForSingleObject(g_cmdWake, INFINITE);
        for (;;) {
            Cmd c;
            EnterCriticalSection(&g_cmdLock);
            if (g_cmdHead == g_cmdTail) { LeaveCriticalSection(&g_cmdLock); break; }
            c = g_cmd[g_cmdHead]; g_cmdHead = (g_cmdHead + 1) % NCMD;
            LeaveCriticalSection(&g_cmdLock);
            char path[400], body[600];
            switch (c.type) {
            case CMD_PLAY_CTX:      /* a = context uri, b = optional track uri to start at */
                if (c.b[0]) wsprintfA(body, "{\"context_uri\":\"%s\",\"offset\":{\"uri\":\"%s\"}}", c.a, c.b);
                else wsprintfA(body, "{\"context_uri\":\"%s\"}", c.a);
                player_call(L"PUT", "/v1/me/player/play", body);
                break;
            case CMD_PLAY_TRACK:
                wsprintfA(body, "{\"uris\":[\"%s\"]}", c.a);
                player_call(L"PUT", "/v1/me/player/play", body);
                break;
            case CMD_TOGGLE: player_call(L"PUT", c.n ? "/v1/me/player/play" : "/v1/me/player/pause", NULL); break;
            case CMD_NEXT:   player_call(L"POST", "/v1/me/player/next", NULL); break;
            case CMD_PREV:   player_call(L"POST", "/v1/me/player/previous", NULL); break;
            case CMD_SEEK:   wsprintfA(path, "/v1/me/player/seek?position_ms=%d", c.n); player_call(L"PUT", path, NULL); break;
            case CMD_VOLUME: wsprintfA(path, "/v1/me/player/volume?volume_percent=%d", c.n); player_call(L"PUT", path, NULL); break;
            case CMD_SHUFFLE: wsprintfA(path, "/v1/me/player/shuffle?state=%s", c.n ? "true" : "false"); player_call(L"PUT", path, NULL); break;
            case CMD_REPEAT: wsprintfA(path, "/v1/me/player/repeat?state=%s", c.n == 2 ? "track" : c.n == 1 ? "context" : "off"); player_call(L"PUT", path, NULL); break;
            case CMD_QUEUE: {
                char p[400] = "/v1/me/player/queue?uri="; form_enc(p, sizeof(p), c.a);
                if (player_call(L"POST", p, NULL) < 300) toast(L"Added to the queue");
                break;
            }
            case CMD_LISTS:  load_playlists(); break;
            case CMD_SEARCH: do_search(c.q); break;
            default: continue;
            }
            if (c.type <= CMD_QUEUE) { Sleep(250); SetEvent(g_pollNow); }
            InvalidateRect(g_wnd, NULL, FALSE);
        }
    }
    return 0;
}

static DWORD WINAPI poll_worker(LPVOID arg) {
    (void)arg;
    int lastSt = -1;
    for (;;) {
        JNode *j = NULL;
        int st = sp_get("/v1/me/player?additional_types=track", &j);
        if (st != lastSt) { logf_("player state: HTTP %d", st); lastSt = st; }
        Player p; memset(&p, 0, sizeof(p));
        if (st == 200 && j) {
            JNode *item = jget(j, "item"), *dev = jget(j, "device");
            p.ok = TRUE; p.haveDevice = dev != NULL;
            p.playing = jget(j, "is_playing") && jget(j, "is_playing")->type == 't';
            p.shuffle = jget(j, "shuffle_state") && jget(j, "shuffle_state")->type == 't';
            const char *rp = jstr(jget(j, "repeat_state"));
            p.repeat = !strcmp(rp, "track") ? 2 : !strcmp(rp, "context") ? 1 : 0;
            p.progress = (int)jnum(jget(j, "progress_ms"));
            p.volume = dev && jget(dev, "volume_percent") && jget(dev, "volume_percent")->type == 'n' ? (int)jnum(jget(dev, "volume_percent")) : -1;
            u8_to_w(jstr(jget(dev, "name")), p.device, 128);
            if (item && item->type == 'o') {
                u8_to_w(jstr(jget(item, "name")), p.song, 512);
                sp_artists(jget(item, "artists"), p.artist, 512);
                p.duration = (int)jnum(jget(item, "duration_ms"));
                lstrcpynA(p.img, img_pick(jget(jget(item, "album"), "images"), 600), sizeof(p.img));
                lstrcpynA(p.trackUri, jstr(jget(item, "uri")), sizeof(p.trackUri));
            }
        } else if (st == 204) p.ok = TRUE;          /* nothing playing anywhere */
        j_free(j);
        p.tick = GetTickCount();
        EnterCriticalSection(&g_stLock);
        p.premiumNeeded = g_pl.premiumNeeded;
        if (p.ok || !g_pl.ok) g_pl = p;
        LeaveCriticalSection(&g_stLock);
        InvalidateRect(g_wnd, NULL, FALSE);
        WaitForSingleObject(g_pollNow, p.ok ? 1500 : 5000);
    }
    return 0;
}

/* ================= UI ================= */
enum { TAB_PLAYING, TAB_LISTS, TAB_SEARCH };
static int g_tab = TAB_PLAYING;
static float g_scroll[3], g_scrollMax[3];
/* pointer: drag to scroll, tap to act */
static BOOL g_down, g_dragging; static int g_downX, g_downY, g_lastY; static float g_vel;
static int g_drag;               /* 0 none, 1 progress bar, 2 volume */
static int g_seekPreview = -1, g_volPreview = -1;
static DWORD g_volSentAt;
static uint32_t g_bgTint = 0x101312, g_bgTarget = 0x101312;
static BOOL g_optPlaying = -1; static DWORD g_optUntil;    /* optimistic play/pause */

/* hit areas, rebuilt every frame */
typedef struct { RECT r; int kind, idx; } Hit;
enum { H_TAB, H_PLAY, H_NEXT, H_PREV, H_SHUF, H_REP, H_BAR, H_VOL, H_LIST, H_TRACK, H_ALBUM, H_QUEUE, H_CONNECT, H_EXIT };
static Hit g_hit[256]; static int g_nHit;
static void hit(int x, int y, int w, int h, int kind, int idx) {
    if (g_nHit < 256) { g_hit[g_nHit].r = (RECT){ x, y, x + w, y + h }; g_hit[g_nHit].kind = kind; g_hit[g_nHit].idx = idx; g_nHit++; }
}
static RECT g_barRect, g_volRect;

static int tabH(void) { return (int)(150 * U); }
static int fmt_time(WCHAR *b, int ms) { return wsprintfW(b, L"%d:%02d", ms / 60000, ms / 1000 % 60); }

static void draw_background(void) {
    /* slowly fade towards a dark tint of the album cover */
    uint32_t a = g_bgTint, b = g_bgTarget;
    int r = (a >> 16 & 255) + (((int)(b >> 16 & 255) - (int)(a >> 16 & 255)) + 15) / 16;
    int g = (a >> 8 & 255) + (((int)(b >> 8 & 255) - (int)(a >> 8 & 255)) + 15) / 16;
    int bl = (a & 255) + (((int)(b & 255) - (int)(a & 255)) + 15) / 16;
    g_bgTint = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)bl;
    for (int y = 0; y < H; y++) {
        float k = 1.0f - (float)y / H;                 /* tint at the top, near-black at the bottom */
        uint32_t c = mix(0x0E100F, g_bgTint, k * k);
        uint32_t *row = g_px + y * W;
        for (int x = 0; x < W; x++) row[x] = c;
    }
}

static void draw_row(int y, int rowH, const Row *r, int kind, int idx, BOOL queueBtn) {
    int pad = (int)(48 * U), th = rowH - (int)(30 * U);
    if (y + rowH < 0 || y > H - tabH()) return;
    const uint32_t *im = img_get(r->img, th, NULL);
    if (im) image(im, th, (float)pad, (float)y + (rowH - th) / 2.0f, 10 * U, 1);
    else { fill_rrect((float)pad, y + (rowH - th) / 2.0f, (float)th, (float)th, 10 * U, C_CARD, 1); ic_note(pad + th / 2.0f, y + rowH / 2.0f, th * 0.5f, C_FAINT); }
    int tx = pad + th + (int)(28 * U), tw = W - tx - pad - (queueBtn ? (int)(100 * U) : 0);
    int lh = (int)(46 * U);
    text(r->name, f_body, C_TEXT, tx, y + rowH / 2 - lh, tw, DT_LEFT);
    text(r->sub, f_small, C_DIM, tx, y + rowH / 2 + (int)(4 * U), tw, DT_LEFT);
    hit(0, y, W - (queueBtn ? (int)(140 * U) : 0), rowH, kind, idx);
    if (queueBtn) {
        float cx = W - pad - 40 * U, cy = y + rowH / 2.0f;
        ring(cx, cy, 34 * U, 3 * U, C_FAINT, 1);
        ic_plus(cx, cy, 44 * U, C_DIM);
        hit(W - (int)(140 * U), y, (int)(140 * U), rowH, H_QUEUE, idx);
    }
}

static void draw_playing(Player *p) {
    int pad = (int)(70 * U);
    int areaH = H - tabH();
    BOOL playing = (g_optPlaying != -1 && GetTickCount() < g_optUntil) ? g_optPlaying : p->playing;
    if (!p->song[0]) {
        float cx = W / 2.0f, cy = areaH * 0.38f;
        fill_circle(cx, cy, 150 * U, C_CARD, 1);
        ic_note(cx, cy, 170 * U, C_FAINT);
        text(L"Nothing playing", f_title, C_TEXT, 0, (int)(cy + 210 * U), W, DT_CENTER);
        text(L"Pick a playlist or search for a song.", f_big, C_DIM, pad, (int)(cy + 290 * U), W - 2 * pad, DT_CENTER);
        return;
    }
    /* cover: as large as fits */
    int cover = (int)fminf(W - 2 * pad - 40 * U, areaH * 0.46f);
    int cx0 = (W - cover) / 2, cy0 = (int)(areaH * 0.07f);
    uint32_t avg = 0;
    const uint32_t *im = img_get(p->img, cover, &avg);
    fill_rrect((float)cx0 + 6 * U, (float)cy0 + 18 * U, (float)cover, (float)cover, 22 * U, 0x000000, 0.35f);   /* soft shadow */
    if (im) { image(im, cover, (float)cx0, (float)cy0, 22 * U, 1); g_bgTarget = mix(0x0E100F, avg, 0.55f); }
    else { fill_rrect((float)cx0, (float)cy0, (float)cover, (float)cover, 22 * U, C_CARD, 1); ic_note(W / 2.0f, cy0 + cover / 2.0f, cover * 0.3f, C_FAINT); }
    int y = cy0 + cover + (int)(56 * U);
    y += text_wrap(p->song, f_title, C_TEXT, pad, y, W - 2 * pad, 2) + (int)(8 * U);
    y += text(p->artist, f_big, C_DIM, pad, y, W - 2 * pad, DT_CENTER) + (int)(48 * U);

    /* progress */
    int pos = p->progress + (playing ? (int)(GetTickCount() - p->tick) : 0);
    if (pos > p->duration) pos = p->duration;
    if (g_seekPreview >= 0) pos = g_seekPreview;
    float frac = p->duration ? (float)pos / p->duration : 0;
    int bx = pad, bw = W - 2 * pad, bh = (int)(8 * U);
    fill_rrect((float)bx, (float)y, (float)bw, (float)bh, bh / 2.0f, C_LINE, 1);
    fill_rrect((float)bx, (float)y, bw * frac, (float)bh, bh / 2.0f, g_drag == 1 ? C_ACCENT : C_TEXT, 1);
    fill_circle(bx + bw * frac, y + bh / 2.0f, (g_drag == 1 ? 18 : 13) * U, C_TEXT, 1);
    g_barRect = (RECT){ bx, y - (int)(40 * U), bx + bw, y + (int)(48 * U) };
    hit(bx - (int)(20 * U), y - (int)(40 * U), bw + (int)(40 * U), (int)(88 * U), H_BAR, 0);
    WCHAR t1[16], t2[16]; fmt_time(t1, pos); fmt_time(t2, p->duration);
    y += bh + (int)(18 * U);
    text(t1, f_small, C_DIM, bx, y, bw, DT_LEFT);
    text(t2, f_small, C_DIM, bx, y, bw, DT_RIGHT);
    y += (int)(90 * U);

    /* controls */
    float mid = W / 2.0f, cyc = y + 80 * U, big = 92 * U, gap = 205 * U;
    fill_circle(mid, cyc, big, C_TEXT, 1);
    if (playing) ic_pause(mid, cyc, 70 * U, 0x0E100F); else ic_play(mid + 6 * U, cyc, 74 * U, 0x0E100F);
    hit((int)(mid - big), (int)(cyc - big), (int)(2 * big), (int)(2 * big), H_PLAY, 0);
    ic_next(mid + gap, cyc, 70 * U, C_TEXT, 1);   hit((int)(mid + gap - 70 * U), (int)(cyc - 70 * U), (int)(140 * U), (int)(140 * U), H_NEXT, 0);
    ic_next(mid - gap, cyc, 70 * U, C_TEXT, -1);  hit((int)(mid - gap - 70 * U), (int)(cyc - 70 * U), (int)(140 * U), (int)(140 * U), H_PREV, 0);
    float side = 375 * U;
    ic_shuffle(mid - side, cyc, 56 * U, p->shuffle ? C_ACCENT : C_DIM);
    if (p->shuffle) fill_circle(mid - side, cyc + 48 * U, 5 * U, C_ACCENT, 1);
    hit((int)(mid - side - 60 * U), (int)(cyc - 60 * U), (int)(120 * U), (int)(120 * U), H_SHUF, 0);
    ic_repeat(mid + side, cyc, 56 * U, p->repeat ? C_ACCENT : C_DIM, p->repeat == 2);
    if (p->repeat) fill_circle(mid + side, cyc + 48 * U, 5 * U, C_ACCENT, 1);
    hit((int)(mid + side - 60 * U), (int)(cyc - 60 * U), (int)(120 * U), (int)(120 * U), H_REP, 0);
    y = (int)(cyc + big + 70 * U);

    /* volume */
    if (p->volume >= 0) {
        int vol = g_volPreview >= 0 ? g_volPreview : p->volume;
        ic_speaker(bx + 26 * U, y + 4 * U, 52 * U, C_DIM);
        int vx = bx + (int)(80 * U), vw = bw - (int)(80 * U);
        fill_rrect((float)vx, (float)y, (float)vw, (float)bh, bh / 2.0f, C_LINE, 1);
        fill_rrect((float)vx, (float)y, vw * vol / 100.0f, (float)bh, bh / 2.0f, g_drag == 2 ? C_ACCENT : C_DIM, 1);
        fill_circle(vx + vw * vol / 100.0f, y + bh / 2.0f, (g_drag == 2 ? 18 : 12) * U, C_TEXT, 1);
        g_volRect = (RECT){ vx, y - (int)(40 * U), vx + vw, y + (int)(48 * U) };
        hit(vx - (int)(20 * U), y - (int)(40 * U), vw + (int)(40 * U), (int)(88 * U), H_VOL, 0);
        y += (int)(70 * U);
    }
    if (p->device[0] && y < areaH - (int)(50 * U)) {
        WCHAR d[200]; wsprintfW(d, L"Playing on %s", p->device);
        text(d, f_small, C_FAINT, pad, areaH - (int)(70 * U), W - 2 * pad, DT_CENTER);
    }
}

static void draw_list_header(const WCHAR *title, int y) {
    text(title, f_head, C_DIM, (int)(48 * U), y, W, DT_LEFT);
}

static void draw_lists(void) {
    int top = (int)(150 * U), rowH = (int)(150 * U);
    if (!g_listsLoaded && !g_listsLoading) { g_listsLoading = TRUE; cmd(CMD_LISTS, 0, NULL, NULL, NULL); }
    int y = top - (int)g_scroll[TAB_LISTS];
    EnterCriticalSection(&g_stLock);
    for (int i = 0; i < g_nLists; i++, y += rowH) draw_row(y, rowH, &g_lists[i], H_LIST, i, FALSE);
    int n = g_nLists; BOOL loaded = g_listsLoaded;
    LeaveCriticalSection(&g_stLock);
    g_scrollMax[TAB_LISTS] = fmaxf(0, n * rowH - (H - tabH() - top) + 40 * U);
    /* fixed header over the list */
    for (int yy = 0; yy < top && yy < H; yy++) for (int x = 0; x < W; x++) g_px[yy * W + x] = mix(g_px[yy * W + x], 0x0E100F, 0.92f);
    text(L"Playlists", f_title, C_TEXT, (int)(48 * U), (int)(50 * U), W, DT_LEFT);
    if (loaded && !n) text(L"No playlists yet.", f_big, C_DIM, 0, (int)(H * 0.4f), W, DT_CENTER);
    if (!loaded) text(L"Loading...", f_big, C_DIM, 0, (int)(H * 0.4f), W, DT_CENTER);
}

static void draw_search(void) {
    int top = (int)(250 * U), rowH = (int)(140 * U);
    int y = top - (int)g_scroll[TAB_SEARCH];
    EnterCriticalSection(&g_stLock);
    int nt = g_nTracks, na = g_nAlbums; BOOL busy = g_searching;
    if (nt) { draw_list_header(L"SONGS", y); y += (int)(60 * U); }
    for (int i = 0; i < nt; i++, y += rowH) draw_row(y, rowH, &g_tracks[i], H_TRACK, i, TRUE);
    if (na) { y += (int)(30 * U); draw_list_header(L"ALBUMS", y); y += (int)(60 * U); }
    for (int i = 0; i < na; i++, y += rowH) draw_row(y, rowH, &g_albums[i], H_ALBUM, i, FALSE);
    BOOL any = g_searchedFor[0] != 0;
    LeaveCriticalSection(&g_stLock);
    g_scrollMax[TAB_SEARCH] = fmaxf(0, (y + g_scroll[TAB_SEARCH]) - top - (H - tabH() - top) + 40 * U);
    for (int yy = 0; yy < top && yy < H; yy++) for (int x = 0; x < W; x++) g_px[yy * W + x] = mix(g_px[yy * W + x], 0x0E100F, 0.92f);
    text(L"Search", f_title, C_TEXT, (int)(48 * U), (int)(50 * U), W, DT_LEFT);
    /* search box background; the real text box sits on top */
    int bx = (int)(48 * U), by = (int)(140 * U), bw = W - 2 * bx, bh = (int)(84 * U);
    fill_rrect((float)bx, (float)by, (float)bw, (float)bh, bh / 2.0f, 0xEDEDED, 1);
    ic_search(bx + 48 * U, by + bh / 2.0f, 46 * U, 0x55595A);
    if (busy) text(L"Searching...", f_big, C_DIM, 0, (int)(H * 0.4f), W, DT_CENTER);
    else if (any && !nt && !na) text(L"No results.", f_big, C_DIM, 0, (int)(H * 0.4f), W, DT_CENTER);
    else if (!any) text(L"Find songs and albums to play.", f_big, C_DIM, 0, (int)(H * 0.4f), W, DT_CENTER);
}

static void draw_tabs(void) {
    int th = tabH(), y0 = H - th;
    for (int y = y0; y < H; y++) for (int x = 0; x < W; x++) g_px[y * W + x] = mix(g_px[y * W + x], 0x0A0B0B, 0.96f);
    for (int x = 0; x < W; x++) put(x, y0, C_LINE, 1);
    const WCHAR *names[3] = { L"Playing", L"Playlists", L"Search" };
    for (int i = 0; i < 3; i++) {
        int x0 = W * i / 3, w = W / 3;
        uint32_t c = g_tab == i ? C_TEXT : C_FAINT;
        float cx = x0 + w / 2.0f, cy = y0 + th * 0.38f;
        if (i == 0) ic_disc(cx, cy, 56 * U, c); else if (i == 1) ic_list(cx, cy, 52 * U, c); else ic_search(cx, cy, 54 * U, c);
        text(names[i], f_tab, c, x0, (int)(y0 + th * 0.62f), w, DT_CENTER);
        if (g_tab == i) fill_rrect(cx - 28 * U, (float)y0 + 2, 56 * U, 5 * U, 2.5f * U, C_ACCENT, 1);
        hit(x0, y0, w, th, H_TAB, i);
    }
}

static void draw_connect(void) {
    float cx = W / 2.0f, cy = H * 0.33f;
    fill_circle(cx, cy, 130 * U, C_CARD, 1);
    ic_disc(cx, cy, 150 * U, C_ACCENT);
    text(L"Hush", f_title, C_TEXT, 0, (int)(cy + 190 * U), W, DT_CENTER);
    text_wrap(L"A calm controller for Spotify. Connect your Spotify account to begin.", f_big, C_DIM,
              (int)(90 * U), (int)(cy + 280 * U), W - (int)(180 * U), 3);
    int bw = (int)(520 * U), bh = (int)(110 * U), bx = (W - bw) / 2, by = (int)(cy + 470 * U);
    fill_rrect((float)bx, (float)by, (float)bw, (float)bh, bh / 2.0f, C_ACCENT, 1);
    text(L"Connect Spotify", f_body, 0x0E100F, bx, by + (bh - (int)(50 * U)) / 2, bw, DT_CENTER);
    hit(bx, by, bw, bh, H_CONNECT, 0);
}

static void render(void) {
    g_nHit = 0;
    make_fonts();
    Player p;
    EnterCriticalSection(&g_stLock); p = g_pl; LeaveCriticalSection(&g_stLock);
    if (!p.song[0] || g_tab != TAB_PLAYING) g_bgTarget = 0x101312;
    draw_background();
    GdiFlush();
    SetBkMode(g_mem, TRANSPARENT);
    if (!g_connected) draw_connect();
    else {
        if (g_tab == TAB_PLAYING) draw_playing(&p);
        else if (g_tab == TAB_LISTS) draw_lists();
        else draw_search();
        draw_tabs();
    }
    /* small exit button when full screen (top-right corner) */
    if (g_full) {
        float x = W - 50 * U, y = 50 * U;
        seg(x - 14 * U, y - 14 * U, x + 14 * U, y + 14 * U, 4 * U, C_FAINT, 1);
        seg(x - 14 * U, y + 14 * U, x + 14 * U, y - 14 * U, 4 * U, C_FAINT, 1);
        hit((int)(x - 50 * U), 0, (int)(100 * U), (int)(100 * U), H_EXIT, 0);
    }
    EnterCriticalSection(&g_stLock);
    BOOL showToast = g_toast[0] && GetTickCount() < g_toastUntil;
    WCHAR tmsg[256]; lstrcpyW(tmsg, g_toast);
    LeaveCriticalSection(&g_stLock);
    if (showToast) {
        int tw = W - (int)(160 * U), th = (int)(96 * U), tx = (int)(80 * U), ty = H - tabH() - th - (int)(30 * U);
        fill_rrect((float)tx, (float)ty, (float)tw, (float)th, 20 * U, 0x2B302E, 0.97f);
        text(tmsg, f_small, C_TEXT, tx + (int)(30 * U), ty + (th - (int)(40 * U)) / 2, tw - (int)(60 * U), DT_CENTER);
    }
    GdiFlush();
}

/* ---------- input ---------- */
static Hit *hit_at(int x, int y) {
    for (int i = g_nHit - 1; i >= 0; i--) { POINT pt = { x, y }; if (PtInRect(&g_hit[i].r, pt)) return &g_hit[i]; }
    return NULL;
}
static void show_edit(void) {
    BOOL want = g_connected && g_tab == TAB_SEARCH;
    if (want) {
        int bx = (int)(48 * U), by = (int)(140 * U), bh = (int)(84 * U);
        int ex = bx + (int)(90 * U), eh = (int)(52 * U);
        MoveWindow(g_edit, ex, by + (bh - eh) / 2, W - ex - bx - (int)(40 * U), eh, TRUE);
    }
    ShowWindow(g_edit, want ? SW_SHOW : SW_HIDE);
    if (want) SetFocus(g_edit); else SetFocus(g_wnd);
}
static void tap(Hit *h, Player *p) {
    switch (h->kind) {
    case H_TAB: g_tab = h->idx; show_edit(); break;
    case H_PLAY: {
        BOOL now = (g_optPlaying != -1 && GetTickCount() < g_optUntil) ? g_optPlaying : p->playing;
        g_optPlaying = !now; g_optUntil = GetTickCount() + 2500;
        cmd(CMD_TOGGLE, !now, NULL, NULL, NULL);
        break;
    }
    case H_NEXT: cmd(CMD_NEXT, 0, NULL, NULL, NULL); break;
    case H_PREV: cmd(CMD_PREV, 0, NULL, NULL, NULL); break;
    case H_SHUF: cmd(CMD_SHUFFLE, !p->shuffle, NULL, NULL, NULL);
                 EnterCriticalSection(&g_stLock); g_pl.shuffle = !p->shuffle; LeaveCriticalSection(&g_stLock); break;
    case H_REP:  { int r = (p->repeat + 1) % 3; cmd(CMD_REPEAT, r, NULL, NULL, NULL);
                   EnterCriticalSection(&g_stLock); g_pl.repeat = r; LeaveCriticalSection(&g_stLock); break; }
    case H_LIST: {
        char uri[128] = "";
        EnterCriticalSection(&g_stLock); if (h->idx < g_nLists) lstrcpyA(uri, g_lists[h->idx].uri); LeaveCriticalSection(&g_stLock);
        if (uri[0]) { cmd(CMD_PLAY_CTX, 0, uri, NULL, NULL); g_tab = TAB_PLAYING; show_edit(); }
        break;
    }
    case H_TRACK: {
        Row r; BOOL ok = FALSE;
        EnterCriticalSection(&g_stLock); if (h->idx < g_nTracks) { r = g_tracks[h->idx]; ok = TRUE; } LeaveCriticalSection(&g_stLock);
        if (ok) {   /* play the song inside its album, so music carries on after it */
            if (r.ctx[0]) cmd(CMD_PLAY_CTX, 0, r.ctx, r.uri, NULL); else cmd(CMD_PLAY_TRACK, 0, r.uri, NULL, NULL);
            g_tab = TAB_PLAYING; show_edit();
        }
        break;
    }
    case H_ALBUM: {
        char uri[128] = "";
        EnterCriticalSection(&g_stLock); if (h->idx < g_nAlbums) lstrcpyA(uri, g_albums[h->idx].uri); LeaveCriticalSection(&g_stLock);
        if (uri[0]) { cmd(CMD_PLAY_CTX, 0, uri, NULL, NULL); g_tab = TAB_PLAYING; show_edit(); }
        break;
    }
    case H_QUEUE: {
        char uri[128] = "";
        EnterCriticalSection(&g_stLock); if (h->idx < g_nTracks) lstrcpyA(uri, g_tracks[h->idx].uri); LeaveCriticalSection(&g_stLock);
        if (uri[0]) cmd(CMD_QUEUE, 0, uri, NULL, NULL);
        break;
    }
    case H_CONNECT: {
        settings_window(GetModuleHandleW(NULL), g_wnd);
        if (sp_load()) {
            g_connected = TRUE;
            logf_("connected");
            SetEvent(g_pollNow);
            g_listsLoaded = FALSE;
        }
        show_edit();
        break;
    }
    case H_EXIT: DestroyWindow(g_wnd); break;
    }
    InvalidateRect(g_wnd, NULL, FALSE);
}
static void slider_to(int kind, int x, Player *p) {
    RECT r = kind == 1 ? g_barRect : g_volRect;
    float f = clampf((float)(x - r.left) / (r.right - r.left), 0, 1);
    if (kind == 1) g_seekPreview = (int)(f * p->duration);
    else {
        g_volPreview = (int)(f * 100 + 0.5f);
        if (GetTickCount() - g_volSentAt > 150) { cmd(CMD_VOLUME, g_volPreview, NULL, NULL, NULL); g_volSentAt = GetTickCount(); }
    }
}

static void set_fullscreen(BOOL on) {
    DWORD style = GetWindowLongW(g_wnd, GWL_STYLE);
    if (on) {
        GetWindowPlacement(g_wnd, &g_wp);
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLongW(g_wnd, GWL_STYLE, (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(g_wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(g_wnd, GWL_STYLE, (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g_wnd, &g_wp);
        SetWindowPos(g_wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    g_full = on;
}

static void resize(int w, int h) {
    if (w < 1 || h < 1) return;
    W = w; H = h;
    U = fminf(W / 1080.0f, H / 1700.0f);       /* fits portrait and landscape windows */
    if (U < 0.3f) U = 0.3f;
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(g_wnd);
    HBITMAP nb = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&g_px, NULL, 0);
    if (!g_mem) g_mem = CreateCompatibleDC(dc);
    SelectObject(g_mem, nb);
    if (g_dib) DeleteObject(g_dib);
    g_dib = nb;
    ReleaseDC(g_wnd, dc);
    g_fontsFor = 0;
    make_fonts();
    show_edit();
}

static WNDPROC g_editProc;
static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_KEYDOWN && wp == VK_RETURN) { SetTimer(g_wnd, 3, 1, NULL); return 0; }
    if (m == WM_CHAR && (wp == '\r' || wp == '\n')) return 0;
    if (m == WM_KEYDOWN && (wp == VK_F11 || wp == VK_ESCAPE)) { SendMessageW(g_wnd, m, wp, lp); return 0; }
    return CallWindowProcW(g_editProc, h, m, wp, lp);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static Player p;
    switch (msg) {
    case WM_SIZE: resize(LOWORD(lp), HIWORD(lp)); InvalidateRect(hwnd, NULL, FALSE); return 0;
    case WM_TIMER:
        if (wp == 1) {                                  /* ~30 fps: animation, progress, scrolling */
            if (!g_down && fabsf(g_vel) > 0.5f) {
                g_scroll[g_tab] = clampf(g_scroll[g_tab] + g_vel, 0, g_scrollMax[g_tab]);
                g_vel *= 0.92f;
            }
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (wp == 2 || wp == 3) {                /* search after typing stops, or Enter */
            KillTimer(hwnd, wp);
            WCHAR q[256]; GetWindowTextW(g_edit, q, 256);
            if (q[0] && lstrcmpW(q, g_searchedFor)) {
                EnterCriticalSection(&g_stLock); g_searching = TRUE; LeaveCriticalSection(&g_stLock);
                g_scroll[TAB_SEARCH] = 0;
                cmd(CMD_SEARCH, 0, NULL, NULL, q);
            }
        }
        return 0;
    case WM_COMMAND:
        if ((HWND)lp == g_edit && HIWORD(wp) == EN_CHANGE) SetTimer(hwnd, 2, 700, NULL);
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, RGB(20, 20, 20));
        SetBkColor((HDC)wp, RGB(0xED, 0xED, 0xED));
        { static HBRUSH br; if (!br) br = CreateSolidBrush(RGB(0xED, 0xED, 0xED)); return (LRESULT)br; }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps);
        render();
        BitBlt(dc, 0, 0, W, H, g_mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        SetCapture(hwnd);
        g_down = TRUE; g_dragging = FALSE; g_downX = x; g_downY = g_lastY = y; g_vel = 0;
        EnterCriticalSection(&g_stLock); p = g_pl; LeaveCriticalSection(&g_stLock);
        Hit *h = hit_at(x, y);
        g_drag = 0;
        if (h && h->kind == H_BAR && p.duration) { g_drag = 1; slider_to(1, x, &p); }
        if (h && h->kind == H_VOL) { g_drag = 2; slider_to(2, x, &p); }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g_down) {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (g_drag) { slider_to(g_drag, x, &p); InvalidateRect(hwnd, NULL, FALSE); return 0; }
            if (!g_dragging && abs(y - g_downY) > 14 * U) g_dragging = TRUE;
            if (g_dragging && g_tab != TAB_PLAYING) {
                float dy = (float)(g_lastY - y);
                g_scroll[g_tab] = clampf(g_scroll[g_tab] + dy, 0, g_scrollMax[g_tab]);
                g_vel = g_vel * 0.5f + dy * 0.5f;
                g_lastY = y;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        ReleaseCapture();
        if (g_drag == 1 && g_seekPreview >= 0) {
            cmd(CMD_SEEK, g_seekPreview, NULL, NULL, NULL);
            EnterCriticalSection(&g_stLock); g_pl.progress = g_seekPreview; g_pl.tick = GetTickCount(); LeaveCriticalSection(&g_stLock);
        }
        if (g_drag == 2 && g_volPreview >= 0) {
            cmd(CMD_VOLUME, g_volPreview, NULL, NULL, NULL);
            EnterCriticalSection(&g_stLock); g_pl.volume = g_volPreview; LeaveCriticalSection(&g_stLock);
        }
        if (!g_drag && !g_dragging) { Hit *h = hit_at(x, y); if (h) tap(h, &p); }
        g_down = FALSE; g_drag = 0; g_seekPreview = g_volPreview = -1;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (g_tab != TAB_PLAYING) {
            g_scroll[g_tab] = clampf(g_scroll[g_tab] - GET_WHEEL_DELTA_WPARAM(wp) * 1.2f * U, 0, g_scrollMax[g_tab]);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_F11) set_fullscreen(!g_full);
        else if (wp == VK_ESCAPE && g_full) set_fullscreen(FALSE);
        else if (wp == VK_SPACE && g_tab != TAB_SEARCH) { Hit h = { {0}, H_PLAY, 0 }; EnterCriticalSection(&g_stLock); p = g_pl; LeaveCriticalSection(&g_stLock); tap(&h, &p); }
        else if (wp == VK_MEDIA_NEXT_TRACK || wp == VK_RIGHT) cmd(CMD_NEXT, 0, NULL, NULL, NULL);
        else if (wp == VK_MEDIA_PREV_TRACK || wp == VK_LEFT) cmd(CMD_PREV, 0, NULL, NULL, NULL);
        return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ 360, 560 }; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmdline, int show) {
    (void)hp; (void)show;
    SetProcessDPIAware();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitializeCriticalSection(&g_logLock);
    InitializeCriticalSection(&g_stLock);
    InitializeCriticalSection(&g_cmdLock);
    InitializeCriticalSection(&g_imgLock);
    char lp[MAX_PATH]; DWORD n = GetTempPathA(MAX_PATH, lp);
    if (n && n < MAX_PATH - 12) { lstrcatA(lp, "Hush.log"); g_log = fopen(lp, "w"); }
    logf_("Hush started");
    g_cmdWake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_pollNow = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_imgWake = CreateEventW(NULL, FALSE, FALSE, NULL);

    g_connected = sp_load();
    if (!g_connected) {   /* offer the Client ID already used by the screensaver */
        HKEY k; WCHAR w[128]; DWORD sz = sizeof(w), type;
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\NowPlayingScreensaver", 0, KEY_READ, &k)) {
            if (!RegQueryValueExW(k, L"ClientId", NULL, &type, (BYTE *)w, &sz) && type == REG_SZ)
                WideCharToMultiByte(CP_UTF8, 0, w, -1, g_clientId, sizeof(g_clientId), NULL, NULL);
            RegCloseKey(k);
        }
    }
    logf_(g_connected ? "spotify: connected" : "spotify: not connected yet");
    g_pl.volume = -1;

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = L"HushPlayer";
    RegisterClassW(&wc);
    BOOL windowed = cmdline && wcsstr(cmdline, L"--windowed") != NULL;
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"Hush", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 540, 900, NULL, NULL, hi, NULL);
    g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, NULL, hi, NULL);
    g_editProc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    SendMessageW(g_edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Songs or albums");
    GetWindowPlacement(g_wnd, &g_wp);
    if (!windowed) set_fullscreen(TRUE); else g_full = FALSE;
    ShowWindow(g_wnd, SW_SHOW);
    RECT rc; GetClientRect(g_wnd, &rc); resize(rc.right, rc.bottom);

    HANDLE t;
    if ((t = CreateThread(NULL, 0, cmd_worker, NULL, 0, NULL))) CloseHandle(t);
    if ((t = CreateThread(NULL, 0, poll_worker, NULL, 0, NULL))) CloseHandle(t);
    if ((t = CreateThread(NULL, 0, img_worker, NULL, 0, NULL))) CloseHandle(t);
    SetTimer(g_wnd, 1, 33, NULL);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    ExitProcess(0);
}
