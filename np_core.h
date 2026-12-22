/* Now Playing - platform-independent rendering core
 * Green flowing particles on black, plus an equalizer that follows the music. */
#ifndef NP_CORE_H
#define NP_CORE_H
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define NP_BARS 40

typedef struct { float x, y, life; int white; } Particle;

typedef struct {
    int w, h, n;
    uint32_t *trail;            /* particle trails, 0x00RRGGBB */
    Particle *p;
    float t;
    float energy;               /* smoothed loudness 0..1 */
    float bar[NP_BARS];         /* current bar heights 0..1 */
    float cap[NP_BARS], capV[NP_BARS];   /* falling peak markers */
    float band3[3];             /* smoothed bass / mid / treble for the emblem */
    float phase[NP_BARS], freq[NP_BARS];
} NP;

static float np_rand(void) { return (float)rand() / (float)RAND_MAX; }

static void np_spawn(NP *a, Particle *q) {
    q->x = np_rand() * a->w; q->y = np_rand() * a->h;
    q->life = 100.0f + np_rand() * 300.0f;
    q->white = (rand() % 14) == 0;
}

static int np_init(NP *a, int w, int h) {
    memset(a, 0, sizeof(*a));
    a->w = w; a->h = h;
    a->n = (int)((float)w * h / 800.0f);
    if (a->n < 120) a->n = 120;
    if (a->n > 5000) a->n = 5000;
    a->p = (Particle *)malloc(sizeof(Particle) * a->n);
    a->trail = (uint32_t *)calloc((size_t)w * h, sizeof(uint32_t));
    if (!a->p || !a->trail) return 0;
    for (int i = 0; i < a->n; i++) np_spawn(a, &a->p[i]);
    for (int i = 0; i < NP_BARS; i++) { a->phase[i] = np_rand() * 6.28f; a->freq[i] = 3.0f + np_rand() * 6.0f; }
    return 1;
}

static void np_free(NP *a) { free(a->p); free(a->trail); a->p = 0; a->trail = 0; }

static uint32_t np_rgb(float r, float g, float b) {
    int R = (int)(r * 255), G = (int)(g * 255), B = (int)(b * 255);
    if (R > 255) R = 255; if (G > 255) G = 255; if (B > 255) B = 255;
    if (R < 0) R = 0; if (G < 0) G = 0; if (B < 0) B = 0;
    return ((uint32_t)R << 16) | ((uint32_t)G << 8) | (uint32_t)B;
}

static void np_add(NP *a, int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= a->w || y >= a->h) return;
    uint32_t d = a->trail[y * a->w + x];
    uint32_t r = ((d >> 16) & 255) + ((c >> 16) & 255); if (r > 255) r = 255;
    uint32_t g = ((d >> 8) & 255) + ((c >> 8) & 255);   if (g > 255) g = 255;
    uint32_t b = (d & 255) + (c & 255);                 if (b > 255) b = 255;
    a->trail[y * a->w + x] = (r << 16) | (g << 8) | b;
}

/* Simulated visualizer for Spotify Connect or other playback not routed through
 * this PC. Local audio takes priority; these are deliberately not measured beats.
 * Wall-clock time keeps animation lively even when drawing on a slower PC. */
static void np_animated_bands(const NP *a, float time, int playing, float *out) {
    const float tau = 6.2831853f;
    float kick = powf(0.5f + 0.5f * cosf(tau * time * 1.95f), 5.0f);
    float snare = powf(0.5f + 0.5f * cosf(tau * time * 1.95f + 3.14159f), 6.0f);
    float hats = powf(0.5f + 0.5f * sinf(tau * time * 3.90f), 4.0f);
    float activity = playing ? 1.0f : 0.55f;
    for (int i = 0; i < NP_BARS; i++) {
        float u = (float)i / (NP_BARS - 1);
        float sweep = 0.5f + 0.5f * sinf(time * 4.8f - u * 13.0f);
        float flutter = 0.5f + 0.5f * sinf(time * a->freq[i] * 2.15f + a->phase[i]);
        float ripple = 0.5f + 0.5f * cosf(time * (7.0f + u * 12.0f) - u * 29.0f);
        float shape = 1.0f - u * 0.35f;
        float beat = kick * 0.65f * expf(-u * 5.0f)
                   + snare * 0.40f * expf(-powf((u - 0.48f) * 4.0f, 2.0f))
                   + hats * 0.34f * u;
        float target = activity * (shape * (0.04f + 0.20f * sweep + 0.29f * flutter * ripple) + beat);
        out[i] = fminf(0.98f, fmaxf(0.035f, target));
    }
}

/* peak:  current output loudness 0..1, or a negative number if unknown
 * bands: NP_BARS spectrum levels 0..1 (bass first), or NULL to fake them from peak */
static void np_step(NP *a, float peak, const float *bands) {
    float t = a->t;
    if (peak < 0) peak = 0;
    float lvl = powf(peak, 0.6f);
    if (bands) {                              /* loudness from the spectrum */
        float sum = 0; for (int i = 0; i < NP_BARS; i++) sum += bands[i];
        lvl = sum / NP_BARS * 1.6f; if (lvl > 1) lvl = 1;
    }
    a->energy += (lvl - a->energy) * (lvl > a->energy ? 0.3f : 0.05f);
    float e = a->energy;
    float quiet = 1.0f - e * 5.0f; if (quiet < 0) quiet = 0;   /* 1 when silent */

    for (int i = 0; i < NP_BARS; i++) {
        float u = (float)i / (NP_BARS - 1);
        /* a gentle rolling wave shows while it's quiet, so the bars never disappear */
        float wave = (0.06f + 0.06f * (0.5f + 0.5f * sinf(t * 1.6f - u * 9.0f))) * quiet;
        float target;
        if (bands) target = bands[i];
        else {
            float shape = 1.0f - 0.45f * u;
            float wob = 0.35f + 0.65f * fabsf(sinf(t * a->freq[i] + a->phase[i]) * cosf(t * a->freq[(i + 7) % NP_BARS] * 0.37f));
            target = lvl * shape * wob * 0.85f;
        }
        if (target < wave) target = wave;
        if (target < 0.03f) target = 0.03f;
        float c = a->bar[i];
        c += (target - c) * (target > c ? 0.85f : 0.27f);       /* snap up, fall smoothly */
        a->bar[i] = c;
        /* peak marker: jumps up with the bar, then falls with gravity */
        if (c >= a->cap[i]) { a->cap[i] = c; a->capV[i] = 0; }
        else { a->capV[i] += 0.0020f; a->cap[i] -= a->capV[i]; if (a->cap[i] < c) a->cap[i] = c; }
    }
    /* bass / mid / treble for the emblem */
    for (int k = 0; k < 3; k++) {
        int from = k * NP_BARS / 3, to = (k + 1) * NP_BARS / 3;
        float m = 0; for (int i = from; i < to; i++) if (a->bar[i] > m) m = a->bar[i];
        a->band3[k] += (m - a->band3[k]) * 0.4f;
    }

    /* fade the trails */
    int total = a->w * a->h;
    for (int i = 0; i < total; i++) {
        uint32_t d = a->trail[i];
        if (!d) continue;
        uint32_t r = (d >> 16) & 255, g = (d >> 8) & 255, b = d & 255;
        a->trail[i] = (((r * 62) >> 6) << 16) | (((g * 62) >> 6) << 8) | ((b * 62) >> 6);
    }

    float scale = 1000.0f / (a->w > a->h ? a->w : a->h);
    float speed = (1.3f + e * 2.2f) / scale;
    float bright = 0.75f + e * 0.9f;
    int big = a->w > 600;
    for (int i = 0; i < a->n; i++) {
        Particle *q = &a->p[i];
        float nx = q->x * scale * 0.004f, ny = q->y * scale * 0.004f;
        float ang = sinf(nx + t * 0.31f) * 2.1f + cosf(ny * 1.3f - t * 0.23f) * 2.1f
                  + sinf((nx + ny) * 0.7f + t * 0.17f) * 1.4f;
        q->x += cosf(ang) * speed;
        q->y += sinf(ang) * speed;
        q->life -= 1.0f;
        if (q->life <= 0 || q->x < 0 || q->y < 0 || q->x >= a->w || q->y >= a->h) { np_spawn(a, q); continue; }
        float f = (q->life < 40 ? q->life / 40.0f : 1.0f) * bright;
        uint32_t c;
        if (q->white) c = np_rgb(0.16f * f, 0.17f * f, 0.16f * f);
        else {
            float k = 0.5f + 0.5f * sinf(q->x / a->w * 3.0f + t * 0.2f);   /* deep to bright green */
            c = np_rgb((0.03f + 0.05f * k) * f, (0.20f + 0.10f * k) * f, (0.08f + 0.04f * k) * f);
        }
        int ix = (int)q->x, iy = (int)q->y;
        np_add(a, ix, iy, c);
        if (big) { np_add(a, ix + 1, iy, c); np_add(a, ix, iy + 1, c); np_add(a, ix + 1, iy + 1, c); }
    }
    a->t += 1.0f / 60.0f;
}

/* blend a color into dst with coverage 0..1 */
static void np_blend(uint32_t *px, uint32_t c, float cov) {
    if (cov <= 0) return; if (cov > 1) cov = 1;
    uint32_t d = *px;
    float r = ((d >> 16) & 255) / 255.0f, g = ((d >> 8) & 255) / 255.0f, b = (d & 255) / 255.0f;
    float R = ((c >> 16) & 255) / 255.0f, G = ((c >> 8) & 255) / 255.0f, B = (c & 255) / 255.0f;
    *px = np_rgb(r + (R - r) * cov, g + (G - g) * cov, b + (B - b) * cov);
}

/* copy trails into dst (w*h) and draw the equalizer.
 * The bars are centred in the box (bx, by, bw, bh) - usually the primary monitor;
 * they span bw*widthFrac, reach up to bh*heightFrac, and stand on by + bh*baseFrac. */
static void np_compose(NP *a, uint32_t *dst, int bx, int by, int bw, int bh,
                       float baseFrac, float widthFrac, float heightFrac) {
    memcpy(dst, a->trail, sizeof(uint32_t) * a->w * a->h);
    float total = bw * widthFrac;
    float slot = total / NP_BARS;
    float barw = slot * 0.62f;
    float rad = barw / 2;
    float maxh = bh * heightFrac;
    float x0 = bx + (bw - total) / 2;
    float base = by + bh * baseFrac;
    float gap = barw * 0.55f;                 /* space between bar and its reflection */
    float capH = barw * 0.45f;
    for (int i = 0; i < NP_BARS; i++) {
        float cx = x0 + slot * (i + 0.5f);
        float hgt = a->bar[i] * maxh; if (hgt < barw) hgt = barw;
        float top = base - hgt;
        float capY = base - a->cap[i] * maxh - capH * 2.2f;   /* peak marker floats above */
        int xa = (int)(cx - rad - 1), xb = (int)(cx + rad + 1);
        int ya = (int)(capY - capH - 2), yb = (int)(base + gap + hgt * 0.45f + 2);
        for (int y = ya; y <= yb; y++) {
            if (y < 0 || y >= a->h) continue;
            float py = y + 0.5f;
            float g = (base - py) / maxh; if (g < 0) g = 0; if (g > 1) g = 1;
            /* green, lighter toward the top */
            uint32_t col = np_rgb((29 + 90 * g) / 255.0f, (185 + 55 * g) / 255.0f, (84 + 70 * g) / 255.0f);
            for (int x = xa; x <= xb; x++) {
                if (x < 0 || x >= a->w) continue;
                float pxf = x + 0.5f, dx = pxf - cx;
                uint32_t *px = &dst[y * a->w + x];
                if (py <= base) {
                    /* the bar: a rounded capsule */
                    float cy = py < top + rad ? top + rad : (py > base - rad ? base - rad : py);
                    float dy = py - cy;
                    np_blend(px, col, rad - sqrtf(dx * dx + dy * dy) + 0.5f);
                    /* the peak marker: a short white-green pill */
                    float ccy = py < capY - capH * 0.5f + rad * 0.5f ? capY - capH * 0.5f + rad * 0.5f
                              : (py > capY + capH * 0.5f - rad * 0.5f ? capY + capH * 0.5f - rad * 0.5f : py);
                    float cdy = py - ccy;
                    if (a->cap[i] > a->bar[i] + 0.01f)
                        np_blend(px, 0xB8F5CC, (rad * 0.5f - sqrtf(dx * dx + cdy * cdy) + 0.5f) * 0.9f);
                } else if (py > base + gap) {
                    /* reflection: the bar mirrored below, fading out */
                    float ry = base + gap - (py - (base + gap));      /* mirrored y */
                    float fade = 1.0f - (py - base - gap) / (hgt * 0.45f + 1);
                    if (fade <= 0) continue;
                    float cy = ry < top + rad ? top + rad : (ry > base - rad ? base - rad : ry);
                    float dy = ry - cy;
                    np_blend(px, 0x1DB954, (rad - sqrtf(dx * dx + dy * dy) + 0.5f) * 0.22f * fade);
                }
            }
        }
    }
}

/* draw an image (BGRA, iw x ih) at (x, y) with rounded corners and a soft shadow */
static void np_draw_image(NP *a, uint32_t *dst, const uint32_t *img, int iw, int ih, int x0, int y0, float rad) {
    int sh = iw / 25 + 2;                                  /* shadow spread */
    for (int y = y0 - sh; y < y0 + ih + sh * 2; y++) {
        if (y < 0 || y >= a->h) continue;
        for (int x = x0 - sh; x < x0 + iw + sh; x++) {
            if (x < 0 || x >= a->w) continue;
            float lx = (float)(x - x0) + 0.5f, ly = (float)(y - y0) + 0.5f;
            /* distance outside the rounded rectangle (negative inside) */
            float qx = fabsf(lx - iw / 2.0f) - (iw / 2.0f - rad);
            float qy = fabsf(ly - ih / 2.0f) - (ih / 2.0f - rad);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
            float d = sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - rad;
            uint32_t *px = &dst[y * a->w + x];
            /* shadow, offset downward */
            float sy = ly - sh * 0.5f;
            float sqx = fabsf(lx - iw / 2.0f) - (iw / 2.0f - rad), sqy = fabsf(sy - ih / 2.0f) - (ih / 2.0f - rad);
            float sox = sqx > 0 ? sqx : 0, soy = sqy > 0 ? sqy : 0;
            float sd = sqrtf(sox * sox + soy * soy) - rad;
            if (sd < sh) np_blend(px, 0, 0.6f * (1.0f - (sd > 0 ? sd / sh : 0)));
            float cov = 0.5f - d;
            if (cov > 0) {
                int ix = x - x0, iy = y - y0;
                if (ix >= 0 && iy >= 0 && ix < iw && iy < ih) np_blend(px, img[iy * iw + ix] & 0xFFFFFF, cov);
            }
        }
    }
}
/* An original emblem: a glowing green disc with five rounded bars that move
 * with the bass, mids and treble. logo (premultiplied BGRA, ls x ls) replaces
 * the disc when the user supplies their own logo.png. */
static void np_draw_emblem(NP *a, uint32_t *dst, float cx, float cy, float r, float glow,
                           const uint32_t *logo, int ls) {
    float pulse = 1.0f + a->energy * 0.06f;
    float R = r * pulse;
    float G = R * (1.0f + glow);                     /* glow radius */
    int xa = (int)(cx - G - 1), xb = (int)(cx + G + 1), ya = (int)(cy - G - 1), yb = (int)(cy + G + 1);
    float bw = R * 0.15f, br = bw / 2;               /* bar width / cap radius */
    static const float baseH[5] = { 0.16f, 0.30f, 0.44f, 0.26f, 0.18f };   /* resting shape */
    for (int y = ya; y <= yb; y++) {
        if (y < 0 || y >= a->h) continue;
        for (int x = xa; x <= xb; x++) {
            if (x < 0 || x >= a->w) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy);
            uint32_t *px = &dst[y * a->w + x];
            if (glow > 0 && d > R * 0.8f && d < G) {
                float k = 1.0f - (d - R * 0.8f) / (G - R * 0.8f);
                np_blend(px, 0x1DB954, k * k * (0.35f + 0.45f * a->energy));
            }
            if (logo) continue;
            float cov = R - d + 0.5f;
            if (cov <= 0) continue;
            np_blend(px, 0x1DB954, cov);
            /* five bars, centred; heights follow bass / mid / treble */
            for (int k = 0; k < 5; k++) {
                float bx = cx + (k - 2) * R * 0.27f;
                float hh = R * (baseH[k] + 0.32f * a->band3[k * 3 / 5]);   /* half height */
                float by = cy + R * 0.02f;
                float qy = fabsf(y + 0.5f - by) - (hh - br); if (qy < 0) qy = 0;
                float qx = fabsf(x + 0.5f - bx);
                float bd = sqrtf(qx * qx + qy * qy);
                float bc = (br - bd + 0.5f) * (cov > 1 ? 1 : cov);
                if (bc > 0) np_blend(px, 0x000000, bc);
            }
        }
    }
    if (logo) {   /* user's own logo, scaled to the disc */
        int x0 = (int)(cx - ls / 2.0f), y0 = (int)(cy - ls / 2.0f);
        for (int y = 0; y < ls; y++) {
            int yy = y0 + y; if (yy < 0 || yy >= a->h) continue;
            for (int x = 0; x < ls; x++) {
                int xx = x0 + x; if (xx < 0 || xx >= a->w) continue;
                uint32_t s = logo[y * ls + x], al = s >> 24;
                if (!al) continue;
                uint32_t d = dst[yy * a->w + xx], ia = 255 - al;
                uint32_t r = ((s >> 16) & 255) + (((d >> 16) & 255) * ia) / 255;
                uint32_t g = ((s >> 8) & 255) + (((d >> 8) & 255) * ia) / 255;
                uint32_t b = (s & 255) + ((d & 255) * ia) / 255;
                dst[yy * a->w + xx] = ((r > 255 ? 255 : r) << 16) | ((g > 255 ? 255 : g) << 8) | (b > 255 ? 255 : b);
            }
        }
    }
}
/* thin rounded progress bar: grey track, green fill, white knob */
static void np_draw_progress(NP *a, uint32_t *dst, int x0, int y0, int w, int h, float frac) {
    if (frac < 0) frac = 0; if (frac > 1) frac = 1;
    float r = h / 2.0f, cy = y0 + r, fx = x0 + w * frac;
    float kr = h * 1.1f;                                   /* knob radius */
    for (int y = (int)(cy - kr - 1); y <= (int)(cy + kr + 1); y++) {
        if (y < 0 || y >= a->h) continue;
        for (int x = x0 - (int)kr - 1; x <= x0 + w + (int)kr + 1; x++) {
            if (x < 0 || x >= a->w) continue;
            float px = x + 0.5f, py = y + 0.5f;
            float cx = px < x0 + r ? x0 + r : (px > x0 + w - r ? x0 + w - r : px);
            float d = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
            uint32_t *p = &dst[y * a->w + x];
            float cov = r - d + 0.5f;
            if (cov > 0) np_blend(p, px <= fx ? 0x1DB954 : 0x4D4D4D, cov);
            float kd = sqrtf((px - fx) * (px - fx) + (py - cy) * (py - cy));
            np_blend(p, 0xFFFFFF, kr - kd + 0.5f);
        }
    }
}
#endif
