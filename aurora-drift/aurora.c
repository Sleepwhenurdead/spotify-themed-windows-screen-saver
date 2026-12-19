/* Aurora Drift - Windows screensaver (.scr)
 *   /s          run full screen
 *   /p <hwnd>   draw in the Screen Saver Settings preview box
 *   /c          settings (shows an About box)
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <ctype.h>
#include "aurora_core.h"

static Aurora g;
static HBITMAP g_dib; static HDC g_memdc; static uint32_t *g_bits;
static BOOL g_preview; static POINT g_start; static BOOL g_haveStart;
static DWORD g_startTick;

static void create_buffer(HWND hwnd, int w, int h) {
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;   /* top-down */
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(hwnd);
    g_dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&g_bits, NULL, 0);
    g_memdc = CreateCompatibleDC(dc);
    SelectObject(g_memdc, g_dib);
    ReleaseDC(hwnd, dc);
    srand(GetTickCount());
    aurora_init(&g, w, h, g_bits);
}

static void quit_saver(HWND hwnd) { if (!g_preview) DestroyWindow(hwnd); }

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        RECT rc; GetClientRect(hwnd, &rc);
        create_buffer(hwnd, rc.right > 0 ? rc.right : 1, rc.bottom > 0 ? rc.bottom : 1);
        SetTimer(hwnd, 1, 16, NULL);
        g_startTick = GetTickCount();
        return 0;
    }
    case WM_TIMER:
        aurora_step(&g);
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
        KillTimer(hwnd, 1);
        aurora_free(&g);
        DeleteDC(g_memdc); DeleteObject(g_dib);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show) {
    (void)hp; (void)show;
    /* parse "/s", "/p 1234", "/p:1234", "/c", "/c:1234" in any case, '-' or '/' */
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
        MessageBoxA(parent,
            "Aurora Drift screensaver\n\n"
            "Glowing particles drifting along a slowly shifting current.\n"
            "There are no settings: it adapts to your screen size automatically.",
            "Aurora Drift", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    WNDCLASSA wc = {0};
    wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "AuroraDriftSaver";
    RegisterClassA(&wc);

    HWND hwnd;
    if (mode == 'p' && parent) {
        g_preview = TRUE;
        RECT rc; GetClientRect(parent, &rc);
        hwnd = CreateWindowExA(0, wc.lpszClassName, "Aurora Drift", WS_CHILD | WS_VISIBLE,
                               0, 0, rc.right, rc.bottom, parent, NULL, hi, NULL);
    } else if (mode == 's') {
        int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        hwnd = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "Aurora Drift", WS_POPUP | WS_VISIBLE,
                               x, y, w, h, NULL, NULL, hi, NULL);
        SetForegroundWindow(hwnd);
    } else {
        return 0;
    }
    if (!hwnd) return 1;

    MSG m;
    while (GetMessage(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessage(&m); }
    return 0;
}
