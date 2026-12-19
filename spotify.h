/* Spotify Web API connection for the Now Playing screensaver.
 *
 * - One-time setup from the screensaver's Settings button: the user makes a free
 *   app on developer.spotify.com, pastes its Client ID, and signs in in the browser.
 *   Sign-in uses PKCE (no client secret); the browser comes back to a tiny web
 *   listener on http://127.0.0.1:8888/callback.
 * - The refresh token is saved in HKEY_CURRENT_USER\Software\NowPlayingScreensaver.
 * - While the screensaver runs, a background thread asks Spotify every 2 seconds
 *   what is playing (song, position, length, cover, artist id) and what's next.
 *
 * Included from nowplaying.c after http/url/image helpers and logf_. */
#include <bcrypt.h>
#include <winsock2.h>
#include <shellapi.h>

#define SP_REDIRECT "http://127.0.0.1:8888/callback"
#define SP_PORT 8888
/* Each app can override these before including this file. */
#ifndef SP_REGKEY
#define SP_REGKEY L"Software\\NowPlayingScreensaver"
#endif
#ifndef SP_SCOPES
#define SP_SCOPES "user-read-playback-state user-read-currently-playing"
#endif
#ifndef SP_APP_NAME
#define SP_APP_NAME "Now Playing"
#endif
#ifndef SP_CFG_HEADLINE
#define SP_CFG_HEADLINE L"Show song progress and what's playing next"
#endif
#ifndef SP_CFG_CONNECTED
#define SP_CFG_CONNECTED "The screensaver now shows progress and what's next."
#endif
#ifndef SP_CFG_OFFLINE
#define SP_CFG_OFFLINE L"Status: not connected. Without this, the screensaver still shows the song from Spotify's window title."
#endif
#ifndef SP_CFG_DISCONNECTED
#define SP_CFG_DISCONNECTED L"Disconnected. The screensaver will only use Spotify's window title again."
#endif

/* ================= tiny JSON parser ================= */
typedef struct JNode JNode;
struct JNode { char type; char *key, *str; double num; JNode *child, *next; };  /* type: o a s n t f z */

static void j_free(JNode *n) {
    while (n) { JNode *nx = n->next; j_free(n->child); free(n->key); free(n->str); free(n); n = nx; }
}
static const char *jp_ws(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++; return p; }
static int jp_hex4(const char *p) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}
static char *jp_string(const char **pp) {          /* *pp points at the opening quote */
    const char *p = *pp + 1;
    size_t cap = 64, n = 0; char *o = (char *)malloc(cap);
    if (!o) return NULL;
    while (*p && *p != '"') {
        if (n + 8 >= cap) { cap *= 2; char *no = (char *)realloc(o, cap); if (!no) { free(o); return NULL; } o = no; }
        if (*p != '\\') { o[n++] = *p++; continue; }
        p++;
        if (!*p) break;
        switch (*p) {
        case 'n': o[n++] = '\n'; break;
        case 't': o[n++] = '\t'; break;
        case 'r': case 'b': case 'f': break;
        case 'u': {
            int c = jp_hex4(p + 1);
            if (c < 0) break;
            p += 4;
            unsigned u = (unsigned)c;
            if (u >= 0xD800 && u < 0xDC00 && p[1] == '\\' && p[2] == 'u') {   /* surrogate pair */
                int c2 = jp_hex4(p + 3);
                if (c2 >= 0xDC00 && c2 < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + ((unsigned)c2 - 0xDC00); p += 6; }
            }
            if (u < 0x80) o[n++] = (char)u;
            else if (u < 0x800) { o[n++] = (char)(0xC0 | u >> 6); o[n++] = (char)(0x80 | (u & 63)); }
            else if (u < 0x10000) { o[n++] = (char)(0xE0 | u >> 12); o[n++] = (char)(0x80 | ((u >> 6) & 63)); o[n++] = (char)(0x80 | (u & 63)); }
            else { o[n++] = (char)(0xF0 | u >> 18); o[n++] = (char)(0x80 | ((u >> 12) & 63)); o[n++] = (char)(0x80 | ((u >> 6) & 63)); o[n++] = (char)(0x80 | (u & 63)); }
            break;
        }
        default: o[n++] = *p;
        }
        p++;
    }
    o[n] = 0;
    if (*p == '"') p++;
    *pp = p;
    return o;
}
static JNode *jp_value(const char **pp, int depth) {
    const char *p = jp_ws(*pp);
    if (depth > 64 || !*p) return NULL;
    JNode *n = (JNode *)calloc(1, sizeof(JNode));
    if (!n) return NULL;
    if (*p == '{' || *p == '[') {
        int obj = *p == '{';
        n->type = obj ? 'o' : 'a';
        p = jp_ws(p + 1);
        JNode **tail = &n->child;
        while (*p && *p != (obj ? '}' : ']')) {
            char *key = NULL;
            if (obj) {
                if (*p != '"') goto bad;
                key = jp_string(&p);
                p = jp_ws(p);
                if (*p != ':') { free(key); goto bad; }
                p++;
            }
            JNode *c = jp_value(&p, depth + 1);
            if (!c) { free(key); goto bad; }
            c->key = key;
            *tail = c; tail = &c->next;
            p = jp_ws(p);
            if (*p == ',') p = jp_ws(p + 1);
        }
        if (*p) p++;
    } else if (*p == '"') { n->type = 's'; n->str = jp_string(&p); }
    else if (!strncmp(p, "true", 4)) { n->type = 't'; p += 4; }
    else if (!strncmp(p, "false", 5)) { n->type = 'f'; p += 5; }
    else if (!strncmp(p, "null", 4)) { n->type = 'z'; p += 4; }
    else {
        char *e; n->type = 'n'; n->num = strtod(p, &e);
        if (e == p) goto bad;
        p = e;
    }
    *pp = p;
    return n;
bad:
    j_free(n);
    return NULL;
}
static JNode *j_parse(const char *text) { const char *p = text; return text ? jp_value(&p, 0) : NULL; }
static JNode *jget(JNode *o, const char *key) {
    if (!o || o->type != 'o') return NULL;
    for (JNode *c = o->child; c; c = c->next) if (c->key && !strcmp(c->key, key)) return c;
    return NULL;
}
static JNode *jat(JNode *a, int i) {
    if (!a || a->type != 'a') return NULL;
    for (JNode *c = a->child; c; c = c->next) if (i-- == 0) return c;
    return NULL;
}
static const char *jstr(JNode *n) { return n && n->type == 's' && n->str ? n->str : ""; }
static double jnum(JNode *n) { return n && n->type == 'n' ? n->num : 0; }

/* ================= helpers ================= */
static void u8_to_w(const char *s, WCHAR *out, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap)) out[0] = 0;
}
/* percent-encode for URLs and form bodies */
static void form_enc(char *dst, int cap, const char *src) {
    int n = lstrlenA(dst);
    for (; *src && n < cap - 4; src++) {
        unsigned char c = (unsigned char)*src;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[n++] = (char)c;
        else n += wsprintfA(dst + n, "%%%02X", c);
    }
    dst[n] = 0;
}
static void b64url(const BYTE *d, int n, char *out) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        unsigned v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        out[o++] = T[v >> 18 & 63]; out[o++] = T[v >> 12 & 63];
        if (i + 1 < n) out[o++] = T[v >> 6 & 63];
        if (i + 2 < n) out[o++] = T[v & 63];
    }
    out[o] = 0;
}
static BOOL sha256(const BYTE *d, ULONG n, BYTE out[32]) {
    BCRYPT_ALG_HANDLE alg = NULL; BCRYPT_HASH_HANDLE h = NULL; BOOL ok = FALSE;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0) {
        if (BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0) == 0) {
            ok = BCryptHashData(h, (PUCHAR)d, n, 0) == 0 && BCryptFinishHash(h, out, 32, 0) == 0;
            BCryptDestroyHash(h);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return ok;
}

/* generic HTTPS request. Returns the HTTP status (0 if it couldn't connect). */
static int http_request(const WCHAR *method, const char *url, const char *headers, const char *body,
                        char **out, DWORD *outLen) {
    if (out) *out = NULL;
    if (outLen) *outLen = 0;
    WCHAR wurl[2048]; u8_to_w(url, wurl, 2048);
    WCHAR host[256], path[2048], extra[2048];
    URL_COMPONENTSW uc = { sizeof(uc) };
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) return 0;
    lstrcatW(path, extra);
    int code = 0;
    HINTERNET s = WinHttpOpen(L"NowPlaying/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : NULL;
    HINTERNET r = c ? WinHttpOpenRequest(c, method, path, NULL, NULL, NULL,
                      uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r) WinHttpSetTimeouts(r, 8000, 8000, 10000, 10000);
    WCHAR wh[4096] = L"";
    if (headers) u8_to_w(headers, wh, 4096);
    DWORD blen = body ? (DWORD)lstrlenA(body) : 0;
    if (r && WinHttpSendRequest(r, wh[0] ? wh : WINHTTP_NO_ADDITIONAL_HEADERS, wh[0] ? (DWORD)-1L : 0,
                                (LPVOID)body, blen, blen, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD sz = sizeof(DWORD), st = 0;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &st, &sz, NULL);
        code = (int)st;
        if (out) {
            DWORD cap = 16384, len = 0, got;
            char *buf = (char *)malloc(cap + 1);
            while (buf && WinHttpReadData(r, buf + len, cap - len, &got) && got) {
                len += got;
                if (len == cap) { cap *= 2; char *nb = (char *)realloc(buf, cap + 1); if (!nb) { free(buf); buf = NULL; break; } buf = nb; }
                if (len > 4 * 1024 * 1024) break;
            }
            if (buf) { buf[len] = 0; *out = buf; if (outLen) *outLen = len; }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return code;
}

/* ================= saved connection ================= */
static CRITICAL_SECTION g_tokLock; static BOOL g_tokLockReady;
static char g_clientId[128], g_refresh[1024], g_access[2048];
static DWORD g_accessUntil;

static void tok_lock(void) {
    if (!g_tokLockReady) { InitializeCriticalSection(&g_tokLock); g_tokLockReady = TRUE; }
    EnterCriticalSection(&g_tokLock);
}
static void tok_unlock(void) { LeaveCriticalSection(&g_tokLock); }

static void reg_get(const WCHAR *name, char *out, DWORD cap) {
    out[0] = 0;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SP_REGKEY, 0, KEY_READ, &k)) return;
    WCHAR w[2048]; DWORD sz = sizeof(w), type;
    if (!RegQueryValueExW(k, name, NULL, &type, (BYTE *)w, &sz) && type == REG_SZ) {
        w[2047] = 0;
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    }
    RegCloseKey(k);
}
static void reg_set(const WCHAR *name, const char *val) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, SP_REGKEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL)) return;
    WCHAR w[2048]; u8_to_w(val, w, 2048);
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)w, (DWORD)(lstrlenW(w) + 1) * sizeof(WCHAR));
    RegCloseKey(k);
}
static BOOL sp_load(void) {
    reg_get(L"ClientId", g_clientId, sizeof(g_clientId));
    reg_get(L"RefreshToken", g_refresh, sizeof(g_refresh));
    return g_clientId[0] && g_refresh[0];
}

/* Read a token response: save the access token, and the new refresh token if Spotify sent one. */
static BOOL sp_take_tokens(const char *json) {
    JNode *j = j_parse(json);
    const char *at = jstr(jget(j, "access_token"));
    BOOL ok = at[0] != 0;
    if (ok) {
        lstrcpynA(g_access, at, sizeof(g_access));
        int ttl = (int)jnum(jget(j, "expires_in")); if (ttl < 60) ttl = 3600;
        g_accessUntil = GetTickCount() + (DWORD)(ttl - 60) * 1000;
        const char *rt = jstr(jget(j, "refresh_token"));
        if (rt[0] && strcmp(rt, g_refresh)) { lstrcpynA(g_refresh, rt, sizeof(g_refresh)); reg_set(L"RefreshToken", g_refresh); }
    } else logf_("spotify api: sign-in refresh refused: %s", jstr(jget(j, "error_description")));
    j_free(j);
    return ok;
}
static BOOL sp_refresh_locked(void) {
    char body[2048] = "grant_type=refresh_token&refresh_token=";
    form_enc(body, sizeof(body), g_refresh);
    lstrcatA(body, "&client_id="); form_enc(body, sizeof(body), g_clientId);
    char *out = NULL;
    int st = http_request(L"POST", "https://accounts.spotify.com/api/token",
                          "Content-Type: application/x-www-form-urlencoded", body, &out, NULL);
    BOOL ok = st == 200 && sp_take_tokens(out);
    if (st != 200) logf_("spotify api: could not refresh sign-in (HTTP %d)", st);
    free(out);
    return ok;
}

/* Call an api.spotify.com path with any method; body is JSON or NULL.
 * Returns the HTTP status; *out gets the parsed JSON answer (may be NULL). */
static int sp_call(const WCHAR *method, const char *path, const char *body, JNode **out) {
    if (out) *out = NULL;
    for (int attempt = 0; attempt < 2; attempt++) {
        char hdr[2200];
        tok_lock();
        if (!g_access[0] || (int)(g_accessUntil - GetTickCount()) < 0) sp_refresh_locked();
        wsprintfA(hdr, "Authorization: Bearer %s%s", g_access, body ? "\r\nContent-Type: application/json" : "");
        tok_unlock();
        char url[2048] = "https://api.spotify.com"; lstrcatA(url, path);
        char *ans = NULL;
        int st = http_request(method, url, hdr, body ? body : (lstrcmpW(method, L"GET") ? "" : NULL), &ans, NULL);
        if (st == 401 && attempt == 0) {            /* token expired early: refresh, try again */
            free(ans);
            tok_lock(); g_access[0] = 0; tok_unlock();
            continue;
        }
        if (out && ans && ans[0]) *out = j_parse(ans);
        free(ans);
        return st;
    }
    return 401;
}
static int sp_get(const char *path, JNode **out) { return sp_call(L"GET", path, NULL, out); }

/* ================= live playback state ================= */
typedef struct {
    BOOL ok;                         /* last request worked */
    DWORD okTick;                    /* when */
    BOOL playing;
    WCHAR song[512], artist[512];
    char trackId[64], artUrl[1024], artistId[64];
    int progress, duration;          /* ms */
    DWORD tick;                      /* when progress was measured */
    int nNext;
    WCHAR next[2][512], nextArtist[2][512];
} SpState;
static SpState g_sp;
static CRITICAL_SECTION g_spLock;
static HANDLE g_spQuit;
static BOOL g_spOn;                  /* connected and polling */

static void sp_artists(JNode *arr, WCHAR *out, int cap) {     /* "A, B, C" */
    char buf[1024] = "";
    for (JNode *a = arr && arr->type == 'a' ? arr->child : NULL; a; a = a->next) {
        if (buf[0]) lstrcatA(buf, ", ");
        if (lstrlenA(buf) + lstrlenA(jstr(jget(a, "name"))) < 1000) lstrcatA(buf, jstr(jget(a, "name")));
    }
    u8_to_w(buf, out, cap);
}

static DWORD WINAPI sp_poller(LPVOID arg) {
    (void)arg;
    char lastTrack[64] = ""; DWORD lastQueue = 0; int lastStatus = -1;
    for (;;) {
        SpState s; memset(&s, 0, sizeof(s));
        JNode *j = NULL;
        int st = sp_get("/v1/me/player/currently-playing?additional_types=track", &j);
        if (st != lastStatus) {
            if (st == 200 || st == 204) logf_("spotify api: connected");
            else logf_("spotify api: request failed (HTTP %d)", st);
            lastStatus = st;
        }
        if (st == 200 && j) {
            JNode *item = jget(j, "item");
            s.ok = TRUE;
            s.playing = jget(j, "is_playing") && jget(j, "is_playing")->type == 't';
            s.progress = (int)jnum(jget(j, "progress_ms"));
            s.tick = GetTickCount();
            if (item && item->type == 'o') {
                u8_to_w(jstr(jget(item, "name")), s.song, 512);
                sp_artists(jget(item, "artists"), s.artist, 512);
                lstrcpynA(s.trackId, jstr(jget(item, "id")), 64);
                s.duration = (int)jnum(jget(item, "duration_ms"));
                lstrcpynA(s.artUrl, jstr(jget(jat(jget(jget(item, "album"), "images"), 0), "url")), 1024);
                lstrcpynA(s.artistId, jstr(jget(jat(jget(item, "artists"), 0), "id")), 64);
            }
        } else if (st == 204) s.ok = TRUE;               /* nothing playing */
        j_free(j);

        /* what's next: ask when the song changes, and every 15 s (the queue can be edited) */
        BOOL changed = strcmp(s.trackId, lastTrack) != 0;
        if (s.ok && s.trackId[0] && (changed || GetTickCount() - lastQueue > 15000)) {
            JNode *q = NULL;
            if (sp_get("/v1/me/player/queue", &q) == 200 && q) {
                JNode *arr = jget(q, "queue");
                for (int i = 0; i < 2; i++) {
                    JNode *t = jat(arr, i);
                    if (!t) break;
                    u8_to_w(jstr(jget(t, "name")), s.next[i], 512);
                    sp_artists(jget(t, "artists"), s.nextArtist[i], 512);
                    if (s.next[i][0]) s.nNext = i + 1;
                }
            }
            j_free(q);
            lastQueue = GetTickCount();
            lstrcpynA(lastTrack, s.trackId, 64);
        } else if (s.ok) {                               /* keep the last queue we saw */
            EnterCriticalSection(&g_spLock);
            s.nNext = g_sp.nNext;
            memcpy(s.next, g_sp.next, sizeof(s.next)); memcpy(s.nextArtist, g_sp.nextArtist, sizeof(s.nextArtist));
            LeaveCriticalSection(&g_spLock);
        }
        if (s.ok) s.okTick = GetTickCount();
        EnterCriticalSection(&g_spLock);
        if (s.ok) g_sp = s;
        else g_sp.ok = FALSE;
        LeaveCriticalSection(&g_spLock);
        if (WaitForSingleObject(g_spQuit, s.ok ? 2000 : 10000) == WAIT_OBJECT_0) break;
    }
    return 0;
}
static void sp_start(void) {
    InitializeCriticalSection(&g_spLock);
    if (!sp_load()) { logf_("spotify api: not connected (use the screensaver's Settings button to connect)"); return; }
    g_spQuit = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 0, sp_poller, NULL, 0, NULL);
    if (t) { CloseHandle(t); g_spOn = TRUE; }
}
/* copy of the live state if it is fresh, else FALSE */
static BOOL sp_snapshot(SpState *out) {
    if (!g_spOn) return FALSE;
    EnterCriticalSection(&g_spLock);
    *out = g_sp;
    LeaveCriticalSection(&g_spLock);
    return out->ok && GetTickCount() - out->okTick < 8000;
}
/* artist photo URL for an artist id (Spotify) */
static BOOL sp_artist_image(const char *artistId, char *url, int cap) {
    if (!artistId[0]) return FALSE;
    char path[128]; wsprintfA(path, "/v1/artists/%s", artistId);
    JNode *j = NULL; BOOL ok = FALSE;
    if (sp_get(path, &j) == 200 && j) {
        const char *u = jstr(jget(jat(jget(j, "images"), 0), "url"));
        if (u[0]) { lstrcpynA(url, u, cap); ok = TRUE; }
    }
    j_free(j);
    return ok;
}

/* ================= Settings window: connect to Spotify ================= */
static HWND g_cfgWnd, g_cfgId, g_cfgStatus, g_cfgConnect, g_cfgUri;
static BOOL g_cfgDone;
static HFONT g_cfgFont, g_cfgBold;
#define ID_CONNECT 101
#define ID_DASH 102
#define ID_DISCONNECT 103
#define ID_CLOSE 104
#define WM_APP_STATUS (WM_APP + 1)

static void cfg_status(const char *msg) {   /* any thread */
    WCHAR *w = (WCHAR *)malloc(1024 * sizeof(WCHAR));
    if (!w) return;
    u8_to_w(msg, w, 1024);
    if (!PostMessageW(g_cfgWnd, WM_APP_STATUS, 0, (LPARAM)w)) free(w);
}

static DWORD WINAPI sp_connect_thread(LPVOID arg) {
    (void)arg;
    char msg[512];
    /* PKCE: a random secret, and its SHA-256 sent with the sign-in link */
    BYTE rnd[64], state[16], hash[32];
    char verifier[100], challenge[60], st[32];
    if (BCryptGenRandom(NULL, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG) ||
        BCryptGenRandom(NULL, state, sizeof(state), BCRYPT_USE_SYSTEM_PREFERRED_RNG)) {
        cfg_status("Could not create a sign-in code. Please try again."); goto done;
    }
    b64url(rnd, sizeof(rnd), verifier);
    b64url(state, sizeof(state), st);
    if (!sha256((BYTE *)verifier, (ULONG)lstrlenA(verifier), hash)) { cfg_status("Could not create a sign-in code."); goto done; }
    b64url(hash, 32, challenge);

    /* listen for the browser coming back */
    WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons(SP_PORT); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&a, sizeof(a)) || listen(ls, 4)) {
        cfg_status("Port 8888 is busy, so sign-in can't finish. Close other apps and try again.");
        if (ls != INVALID_SOCKET) closesocket(ls);
        goto done;
    }

    char link[2048] = "https://accounts.spotify.com/authorize?response_type=code&client_id=";
    form_enc(link, sizeof(link), g_clientId);
    lstrcatA(link, "&redirect_uri="); form_enc(link, sizeof(link), SP_REDIRECT);
    lstrcatA(link, "&scope="); form_enc(link, sizeof(link), SP_SCOPES);
    lstrcatA(link, "&code_challenge_method=S256&code_challenge="); lstrcatA(link, challenge);
    lstrcatA(link, "&state="); lstrcatA(link, st);
    ShellExecuteA(NULL, "open", link, NULL, NULL, SW_SHOWNORMAL);
    cfg_status("Your browser opened Spotify. Log in and click Agree, then come back here...");

    char code[1024] = "", err[128] = "";
    DWORD until = GetTickCount() + 300000;          /* wait up to 5 minutes */
    while (!code[0] && !err[0] && (int)(until - GetTickCount()) > 0) {
        fd_set fs; FD_ZERO(&fs); FD_SET(ls, &fs);
        struct timeval tv = { 1, 0 };
        if (select(0, &fs, NULL, NULL, &tv) <= 0) continue;
        SOCKET cs = accept(ls, NULL, NULL);
        if (cs == INVALID_SOCKET) continue;
        char req[8192]; int n = 0, got;
        DWORD to = 3000; setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof(to));
        while (n < (int)sizeof(req) - 1 && (got = recv(cs, req + n, sizeof(req) - 1 - n, 0)) > 0) {
            n += got; req[n] = 0;
            if (strstr(req, "\r\n\r\n")) break;
        }
        req[n] = 0;
        const char *page = "<html><body style='font-family:sans-serif;background:#121212;color:#fff;text-align:center;padding-top:80px'>"
                           "<h2>" SP_APP_NAME " is connected</h2><p>You can close this tab.</p></body></html>";
        BOOL ours = !strncmp(req, "GET /callback?", 14);
        if (ours) {
            char *q = req + 14, *end = strchr(q, ' '); if (end) *end = 0;
            char gotState[64] = "";
            for (char *part = strtok(q, "&"); part; part = strtok(NULL, "&")) {
                if (!strncmp(part, "code=", 5)) lstrcpynA(code, part + 5, sizeof(code));
                else if (!strncmp(part, "error=", 6)) lstrcpynA(err, part + 6, sizeof(err));
                else if (!strncmp(part, "state=", 6)) lstrcpynA(gotState, part + 6, sizeof(gotState));
            }
            if (code[0] && strcmp(gotState, st)) { code[0] = 0; lstrcpyA(err, "state_mismatch"); }
            if (err[0]) page = "<html><body style='font-family:sans-serif;background:#121212;color:#fff;text-align:center;padding-top:80px'>"
                               "<h2>Not connected</h2><p>Go back to the " SP_APP_NAME " settings window.</p></body></html>";
        } else page = "<html><body>Not found</body></html>";
        char resp[1024];
        wsprintfA(resp, "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s",
                  ours ? "200 OK" : "404 Not Found", lstrlenA(page), page);
        send(cs, resp, lstrlenA(resp), 0);
        closesocket(cs);
    }
    closesocket(ls);
    if (!code[0]) {
        if (err[0]) { wsprintfA(msg, "Spotify said: %s. Click Connect to try again.", err); cfg_status(msg); }
        else cfg_status("Timed out waiting for the browser. Click Connect to try again.");
        goto done;
    }

    /* swap the code for tokens */
    char body[4096] = "grant_type=authorization_code&code=";
    lstrcatA(body, code);
    lstrcatA(body, "&redirect_uri="); form_enc(body, sizeof(body), SP_REDIRECT);
    lstrcatA(body, "&client_id="); form_enc(body, sizeof(body), g_clientId);
    lstrcatA(body, "&code_verifier="); lstrcatA(body, verifier);
    char *out = NULL;
    int s = http_request(L"POST", "https://accounts.spotify.com/api/token",
                         "Content-Type: application/x-www-form-urlencoded", body, &out, NULL);
    JNode *j = j_parse(out);
    const char *rt = jstr(jget(j, "refresh_token"));
    if (s == 200 && rt[0]) {
        lstrcpynA(g_refresh, rt, sizeof(g_refresh));
        reg_set(L"ClientId", g_clientId);
        reg_set(L"RefreshToken", g_refresh);
        tok_lock(); sp_take_tokens(out); tok_unlock();
        JNode *me = NULL;
        char name[256] = "your account";
        if (sp_get("/v1/me", &me) == 200 && me && jstr(jget(me, "display_name"))[0])
            lstrcpynA(name, jstr(jget(me, "display_name")), sizeof(name));
        j_free(me);
        wsprintfA(msg, "Connected as %s. " SP_CFG_CONNECTED, name);
        cfg_status(msg);
    } else {
        wsprintfA(msg, "Sign-in failed (HTTP %d): %s", s, j ? jstr(jget(j, "error_description")) : "no answer");
        cfg_status(msg);
    }
    j_free(j);
    free(out);
done:
    PostMessageW(g_cfgWnd, WM_APP_STATUS + 1, 0, 0);   /* re-enable the button */
    return 0;
}

static LRESULT CALLBACK CfgProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_DASH:
            ShellExecuteA(NULL, "open", "https://developer.spotify.com/dashboard", NULL, NULL, SW_SHOWNORMAL);
            return 0;
        case ID_CONNECT: {
            WCHAR w[128]; GetWindowTextW(g_cfgId, w, 128);
            char id[128]; WideCharToMultiByte(CP_UTF8, 0, w, -1, id, 128, NULL, NULL);
            char clean[128]; int n = 0;                     /* keep letters and digits only */
            for (char *p = id; *p && n < 127; p++) if (isalnum((unsigned char)*p)) clean[n++] = *p;
            clean[n] = 0;
            if (n < 20) { SetWindowTextW(g_cfgStatus, L"Paste the Client ID from your Spotify app first (a long code of letters and numbers)."); return 0; }
            lstrcpyA(g_clientId, clean);
            EnableWindow(g_cfgConnect, FALSE);
            HANDLE t = CreateThread(NULL, 0, sp_connect_thread, NULL, 0, NULL);
            if (t) CloseHandle(t); else EnableWindow(g_cfgConnect, TRUE);
            return 0;
        }
        case ID_DISCONNECT:
            RegDeleteKeyW(HKEY_CURRENT_USER, SP_REGKEY);
            g_refresh[0] = g_access[0] = 0;
            SetWindowTextW(g_cfgStatus, SP_CFG_DISCONNECTED);
            return 0;
        case ID_CLOSE: DestroyWindow(h); return 0;
        }
        break;
    case WM_APP_STATUS:
        SetWindowTextW(g_cfgStatus, (WCHAR *)lp);
        free((WCHAR *)lp);
        return 0;
    case WM_APP_STATUS + 1:
        EnableWindow(g_cfgConnect, TRUE);
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        if ((HWND)lp == g_cfgStatus) SetTextColor((HDC)wp, RGB(0, 120, 50));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY: g_cfgDone = TRUE; return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void settings_window(HINSTANCE hi, HWND parent) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = CfgProc; wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = L"NowPlayingSettings";
    RegisterClassW(&wc);   /* fails harmlessly if already registered */
    HDC sdc = GetDC(NULL); int dpi = GetDeviceCaps(sdc, LOGPIXELSY); ReleaseDC(NULL, sdc);
#define S(v) MulDiv(v, dpi, 96)
    g_cfgFont = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_cfgBold = CreateFontW(-S(18), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    int W = S(560), H = S(520);
    RECT wr = { 0, 0, W, H };
    AdjustWindowRect(&wr, WS_CAPTION | WS_SYSMENU, FALSE);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    g_cfgWnd = CreateWindowExW(0, wc.lpszClassName, L"" SP_APP_NAME " settings", WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                               ww, wh, parent, NULL, hi, NULL);
    int x = S(20), w = W - S(40), y = S(16);
#define CTL(cls, text, style, yy, hh, id) do { HWND c_ = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | (style), x, yy, w, hh, g_cfgWnd, (HMENU)(INT_PTR)(id), hi, NULL); SendMessageW(c_, WM_SETFONT, (WPARAM)g_cfgFont, TRUE); last_ = c_; } while (0)
    HWND last_;
    CTL(L"STATIC", SP_CFG_HEADLINE, 0, y, S(28), 0);
    SendMessageW(last_, WM_SETFONT, (WPARAM)g_cfgBold, TRUE);
    y += S(34);
    CTL(L"STATIC", L"This needs a one-time connection to your Spotify account. It's free and takes about 2 minutes:", 0, y, S(40), 0);
    y += S(46);
    CTL(L"STATIC", L"1.  Click \"Open Spotify dashboard\" and log in with your Spotify account.", 0, y, S(22), 0); y += S(26);
    CTL(L"STATIC", L"2.  Click \"Create app\". Give it any name and description.", 0, y, S(22), 0); y += S(26);
    CTL(L"STATIC", L"3.  In \"Redirect URIs\", paste this address and click Add:", 0, y, S(22), 0); y += S(26);
    CTL(L"EDIT", L"" SP_REDIRECT, ES_READONLY | WS_BORDER | ES_CENTER, y, S(26), 0); g_cfgUri = last_; y += S(34);
    CTL(L"STATIC", L"4.  Tick \"Web API\", agree to the terms and click Save.", 0, y, S(22), 0); y += S(26);
    CTL(L"STATIC", L"5.  Copy the app's Client ID, paste it below and click Connect.", 0, y, S(22), 0); y += S(30);
    CTL(L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, y, S(28), 0); g_cfgId = last_; y += S(38);
    if (g_clientId[0]) { WCHAR w2[128]; u8_to_w(g_clientId, w2, 128); SetWindowTextW(g_cfgId, w2); }
    int bw3 = (w - S(20)) / 3;
    HWND b1 = CreateWindowExW(0, L"BUTTON", L"Open Spotify dashboard", WS_CHILD | WS_VISIBLE | WS_TABSTOP, x, y, bw3, S(32), g_cfgWnd, (HMENU)ID_DASH, hi, NULL);
    g_cfgConnect = CreateWindowExW(0, L"BUTTON", L"Connect", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, x + bw3 + S(10), y, bw3, S(32), g_cfgWnd, (HMENU)ID_CONNECT, hi, NULL);
    HWND b3 = CreateWindowExW(0, L"BUTTON", L"Disconnect", WS_CHILD | WS_VISIBLE | WS_TABSTOP, x + 2 * (bw3 + S(10)), y, bw3, S(32), g_cfgWnd, (HMENU)ID_DISCONNECT, hi, NULL);
    SendMessageW(b1, WM_SETFONT, (WPARAM)g_cfgFont, TRUE); SendMessageW(g_cfgConnect, WM_SETFONT, (WPARAM)g_cfgFont, TRUE); SendMessageW(b3, WM_SETFONT, (WPARAM)g_cfgFont, TRUE);
    y += S(44);
    CTL(L"STATIC", g_refresh[0] ? L"Status: connected." : SP_CFG_OFFLINE,
        0, y, S(44), 0);
    g_cfgStatus = last_; y += S(50);
    HWND bc = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | WS_TABSTOP, x + w - S(120), y, S(120), S(30), g_cfgWnd, (HMENU)ID_CLOSE, hi, NULL);
    SendMessageW(bc, WM_SETFONT, (WPARAM)g_cfgFont, TRUE);
#undef CTL
#undef S
    /* runs until the window closes, so an app can open it and carry on afterwards */
    MSG msg;
    g_cfgDone = FALSE;
    while (!g_cfgDone && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_cfgWnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
}
