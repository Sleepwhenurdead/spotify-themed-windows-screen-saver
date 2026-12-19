/* Aurora Drift - platform-independent rendering core */
#ifndef AURORA_CORE_H
#define AURORA_CORE_H
#include <math.h>
#include <stdlib.h>
#include <stdint.h>

typedef struct { float x, y, life; } Particle;

typedef struct {
    int w, h, n;
    uint32_t *px;      /* 0x00RRGGBB, w*h */
    Particle *p;
    float t;
} Aurora;

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

static void spawn(Aurora *a, Particle *q) {
    q->x = frand() * a->w; q->y = frand() * a->h;
    q->life = 100.0f + frand() * 300.0f;
}

static int aurora_init(Aurora *a, int w, int h, uint32_t *buffer) {
    a->w = w; a->h = h; a->px = buffer; a->t = 0;
    a->n = (int)((float)w * h / 700.0f);
    if (a->n < 150) a->n = 150;
    if (a->n > 6000) a->n = 6000;
    a->p = (Particle *)malloc(sizeof(Particle) * a->n);
    if (!a->p) return 0;
    for (int i = 0; i < w * h; i++) a->px[i] = 0;
    for (int i = 0; i < a->n; i++) spawn(a, &a->p[i]);
    return 1;
}

static void aurora_free(Aurora *a) { free(a->p); a->p = 0; }

static uint32_t hsv(float hdeg, float s, float v) {
    hdeg = fmodf(hdeg, 360.0f); if (hdeg < 0) hdeg += 360.0f;
    float c = v * s, x = c * (1 - fabsf(fmodf(hdeg / 60.0f, 2) - 1)), m = v - c;
    float r, g, b;
    if (hdeg < 60) { r = c; g = x; b = 0; } else if (hdeg < 120) { r = x; g = c; b = 0; }
    else if (hdeg < 180) { r = 0; g = c; b = x; } else if (hdeg < 240) { r = 0; g = x; b = c; }
    else if (hdeg < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
    return ((uint32_t)((r + m) * 255) << 16) | ((uint32_t)((g + m) * 255) << 8) | (uint32_t)((b + m) * 255);
}

static void plot_add(Aurora *a, int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= a->w || y >= a->h) return;
    uint32_t d = a->px[y * a->w + x];
    uint32_t r = ((d >> 16) & 255) + ((c >> 16) & 255); if (r > 255) r = 255;
    uint32_t g = ((d >> 8) & 255) + ((c >> 8) & 255);   if (g > 255) g = 255;
    uint32_t b = (d & 255) + (c & 255);                 if (b > 255) b = 255;
    a->px[y * a->w + x] = (r << 16) | (g << 8) | b;
}

/* advance one frame (~60 fps) */
static void aurora_step(Aurora *a) {
    int total = a->w * a->h;
    /* fade trails: multiply every channel by 62/64 */
    for (int i = 0; i < total; i++) {
        uint32_t d = a->px[i];
        if (!d) continue;
        uint32_t r = (d >> 16) & 255, g = (d >> 8) & 255, b = d & 255;
        r = (r * 62) >> 6; g = (g * 62) >> 6; b = (b * 62) >> 6;
        a->px[i] = (r << 16) | (g << 8) | b;
    }
    float scale = 1000.0f / (a->w > a->h ? a->w : a->h);   /* resolution independent */
    float speed = 1.6f / scale;
    float t = a->t;
    int big = a->w > 600;
    for (int i = 0; i < a->n; i++) {
        Particle *q = &a->p[i];
        float nx = q->x * scale * 0.004f, ny = q->y * scale * 0.004f;
        float ang = sinf(nx + t * 0.31f) * 2.1f + cosf(ny * 1.3f - t * 0.23f) * 2.1f
                  + sinf((nx + ny) * 0.7f + t * 0.17f) * 1.4f;
        q->x += cosf(ang) * speed;
        q->y += sinf(ang) * speed;
        q->life -= 1.0f;
        if (q->life <= 0 || q->x < 0 || q->y < 0 || q->x >= a->w || q->y >= a->h) { spawn(a, q); continue; }
        float hue = t * 12.0f + (q->x / a->w) * 140.0f + (q->y / a->h) * 60.0f + 160.0f;
        float fade = q->life < 40 ? q->life / 40.0f : 1.0f;
        uint32_t c = hsv(hue, 0.7f, 0.34f * fade);
        int ix = (int)q->x, iy = (int)q->y;
        plot_add(a, ix, iy, c);
        if (big) { plot_add(a, ix + 1, iy, c); plot_add(a, ix, iy + 1, c); plot_add(a, ix + 1, iy + 1, c); }
    }
    a->t += 1.0f / 60.0f;
}
#endif
