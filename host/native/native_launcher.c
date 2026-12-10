/* The launch screen. See native_launcher.h.
 *
 * Laid out like a game page of the Steam library, measured on it: the
 * player's own library banner and logo (launcher_art.py, from their Steam
 * cache), the play bar (the green Play button, cloud status, last played,
 * saves and game files), the strip under it, a blue-headed panel with the
 * sync steps, the save slots and game files on the right, and a footer with
 * the buttons.
 * A conflict opens a dialog over all of it, as Steam's own cloud conflict
 * does. Everything is drawn here, shapes by coverage and text through
 * FreeType; the banner and the page background are drawn once and copied.
 *
 * Only the Switch build and the PC preview compile it: the PC game build has
 * no use for it and does not link FreeType. */
#if defined(__SWITCH__) || defined(ISAAC_LAUNCHER_PREVIEW)
#include "native_launcher.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#define W ISAAC_LAUNCHER_W
#define H ISAAC_LAUNCHER_H

/* Steam's library palette, measured on its game page. */
#define C_NAV        0x171d25   /* the footer */
#define C_PAGE_TOP   0x272a31
#define C_PAGE_BOT   0x1e1f23
#define C_TEXT       0xdcdedf
#define C_TEXT2      0x9aa0a6
#define C_DIM        0x6f7a85
#define C_LABEL      0xc5c8cc   /* the play bar's labels: brighter than their values */
#define C_VALUE      0x8b929a
#define C_ACCENT     0x66c0f4
#define C_BLUE       0x1a9fff
#define C_GREEN_L    0x4fc82f   /* the Play button, left to right */
#define C_GREEN_R    0x19b14e
#define C_OK         0x6dbf3a
#define C_WARN       0xe8b33a
#define C_BAD        0xe0574a
#define C_PANEL      0x000000
#define C_BTN        0x3d4450   /* a plain button */
#define C_BTN_BLUE   0x3793e9   /* the default button */
#define C_ICON_BTN   0x363a41
#define C_STRIP      0x2c2f36   /* the strip under the play bar */
#define C_NOTE_TOP   0x262931   /* a notice: blue edge, grey body */
#define C_NOTE_BOT   0x2d333d
#define C_NOTE_EDGE  0x1f5681
#define C_FEAT_HEAD  0x135787   /* a panel with a blue head, as Steam's Featured */
#define C_FEAT_TOP   0x252c35
#define C_FEAT_BOT   0x2a333c
#define C_SIDE_TOP   0x262930   /* the right column's panels */
#define C_SIDE_BOT   0x30353f
#define C_SIDE_HEAD  0x94a1a6
#define C_METER_BG   0x060a0e
#define C_METER      0x2d73ff

#define HERO_H      ISAAC_LAUNCHER_HERO_H
#define BAR_TOP     HERO_H
#define BAR_H       70
#define STRIP_TOP   (BAR_TOP + BAR_H + 8)
#define STRIP_H     30
#define BODY_TOP    (STRIP_TOP + STRIP_H + 12)
#define FOOT_TOP    680
#define LEFT_X      20
#define RIGHT_X     864
#define RIGHT_W     (W - 20 - RIGHT_X)
#define LEFT_W      (RIGHT_X - 20 - LEFT_X)

static uint32_t *g_px;
static int g_stride;
static int g_cw = W, g_ch = H;     /* the buffer being drawn: the page, or the panel */

/* ---- pixels ---------------------------------------------------------------- */

static inline uint32_t pack(uint32_t rgb) {
    return ((rgb >> 16) & 0xff) | (rgb & 0xff00) | ((rgb & 0xff) << 16) | 0xff000000u;
}

static inline void blend(int x, int y, uint32_t rgb, int a) {
    if (a <= 0 || (unsigned)x >= (unsigned)g_cw || (unsigned)y >= (unsigned)g_ch) return;
    uint32_t *d = &g_px[y * g_stride + x];
    if (a >= 255) { *d = pack(rgb); return; }
    int dr = *d & 0xff, dg = (*d >> 8) & 0xff, db = (*d >> 16) & 0xff;
    int r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
    dr += ((r - dr) * a) / 255;
    dg += ((g - dg) * a) / 255;
    db += ((b - db) * a) / 255;
    *d = (uint32_t)dr | (uint32_t)dg << 8 | (uint32_t)db << 16 | 0xff000000u;
}

static uint32_t mix(uint32_t a, uint32_t b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    uint32_t out = 0;
    for (int s = 0; s <= 16; s += 8) {
        float ca = (a >> s) & 0xff, cb = (b >> s) & 0xff;
        out |= (uint32_t)(ca + (cb - ca) * t + 0.5f) << s;
    }
    return out;
}

static inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static void rect(int x, int y, int w, int h, uint32_t rgb, int a) {
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) blend(i, j, rgb, a);
}

/* A rounded rectangle; with `c2` != c1 a gradient, left to right or top to
 * bottom. Coverage comes from the box's signed distance. */
static void rrect_grad(float x, float y, float w, float h, float r, uint32_t c1, uint32_t c2,
                       int vertical, int a) {
    float cx = x + w / 2, cy = y + h / 2, hw = w / 2, hh = h / 2;
    for (int j = (int)floorf(y); j < (int)ceilf(y + h); ++j) {
        for (int i = (int)floorf(x); i < (int)ceilf(x + w); ++i) {
            float qx = fabsf(i + 0.5f - cx) - (hw - r), qy = fabsf(j + 0.5f - cy) - (hh - r);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
            float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
            float cov = clamp01(0.5f - d);
            if (cov <= 0) continue;
            uint32_t c = c1 == c2 ? c1 : mix(c1, c2, vertical ? (j - y) / h : (i - x) / w);
            blend(i, j, c, (int)(cov * a));
        }
    }
}

static void rrect(float x, float y, float w, float h, float r, uint32_t rgb, int a) {
    rrect_grad(x, y, w, h, r, rgb, rgb, 0, a);
}

/* An outline `t` wide just inside the box. */
static void rrect_line(float x, float y, float w, float h, float r, float t, uint32_t rgb, int a) {
    float cx = x + w / 2, cy = y + h / 2, hw = w / 2, hh = h / 2;
    for (int j = (int)floorf(y); j < (int)ceilf(y + h); ++j) {
        for (int i = (int)floorf(x); i < (int)ceilf(x + w); ++i) {
            float qx = fabsf(i + 0.5f - cx) - (hw - r), qy = fabsf(j + 0.5f - cy) - (hh - r);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
            float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
            float cov = clamp01(0.5f - d) * clamp01(0.5f + d + t);
            if (cov > 0) blend(i, j, rgb, (int)(cov * a));
        }
    }
}

static void circle(float cx, float cy, float r, uint32_t rgb, int a) {
    for (int j = (int)(cy - r - 1); j <= (int)(cy + r + 1); ++j)
        for (int i = (int)(cx - r - 1); i <= (int)(cx + r + 1); ++i) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float cov = clamp01(r + 0.5f - sqrtf(dx * dx + dy * dy));
            if (cov > 0) blend(i, j, rgb, (int)(cov * a));
        }
}

/* A stroke from (x0,y0) to (x1,y1), `t` wide, round ends. */
static void line(float x0, float y0, float x1, float y1, float t, uint32_t rgb, int a) {
    float minx = fminf(x0, x1) - t, maxx = fmaxf(x0, x1) + t;
    float miny = fminf(y0, y1) - t, maxy = fmaxf(y0, y1) + t;
    float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
    for (int j = (int)miny; j <= (int)maxy; ++j)
        for (int i = (int)minx; i <= (int)maxx; ++i) {
            float px = i + 0.5f - x0, py = j + 0.5f - y0;
            float k = len2 > 0 ? clamp01((px * vx + py * vy) / len2) : 0;
            float dx = px - vx * k, dy = py - vy * k;
            float cov = clamp01(t / 2 + 0.5f - sqrtf(dx * dx + dy * dy));
            if (cov > 0) blend(i, j, rgb, (int)(cov * a));
        }
}

static void triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgb, int a) {
    float xs[3] = { x0, x1, x2 }, ys[3] = { y0, y1, y2 };
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    float sign = area < 0 ? -1.0f : 1.0f;
    for (int j = (int)fminf(y0, fminf(y1, y2)) - 1; j <= (int)fmaxf(y0, fmaxf(y1, y2)) + 1; ++j)
        for (int i = (int)fminf(x0, fminf(x1, x2)) - 1; i <= (int)fmaxf(x0, fmaxf(x1, x2)) + 1; ++i) {
            float d = 1e9f;
            for (int e = 0; e < 3; ++e) {
                float ax = xs[e], ay = ys[e], bx = xs[(e + 1) % 3], by = ys[(e + 1) % 3];
                float ex = bx - ax, ey = by - ay, l = sqrtf(ex * ex + ey * ey);
                float de = sign * (ex * (j + 0.5f - ay) - ey * (i + 0.5f - ax)) / l;
                if (de < d) d = de;
            }
            float cov = clamp01(d + 0.5f);
            if (cov > 0) blend(i, j, rgb, (int)(cov * a));
        }
}

/* An arc of a ring: `start` and `span` in turns, clockwise from twelve. */
static void arc(float cx, float cy, float r, float t, float start, float span, uint32_t rgb, int a) {
    const float TAU = 6.2831853f;
    for (int j = (int)(cy - r - t); j <= (int)(cy + r + t); ++j)
        for (int i = (int)(cx - r - t); i <= (int)(cx + r + t); ++i) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy, dist = sqrtf(dx * dx + dy * dy);
            float cov = clamp01(t / 2 + 0.5f - fabsf(dist - r));
            if (cov <= 0) continue;
            float turn = atan2f(dx, -dy) / TAU;
            float rel = turn - start;
            rel -= floorf(rel);
            if (rel > span) continue;
            /* fade the tail in */
            blend(i, j, rgb, (int)(cov * a * (0.25f + 0.75f * rel / span)));
        }
}

static void spinner(float cx, float cy, float r, float t, uint32_t rgb) {
    arc(cx, cy, r, r * 0.28f, t * 1.3f, 0.72f, rgb, 255);
}

static void check(float cx, float cy, float s, uint32_t rgb) {
    line(cx - s * 0.45f, cy + s * 0.02f, cx - s * 0.12f, cy + s * 0.35f, s * 0.2f, rgb, 255);
    line(cx - s * 0.12f, cy + s * 0.35f, cx + s * 0.5f, cy - s * 0.35f, s * 0.2f, rgb, 255);
}

static void cross(float cx, float cy, float s, uint32_t rgb) {
    line(cx - s * 0.36f, cy - s * 0.36f, cx + s * 0.36f, cy + s * 0.36f, s * 0.2f, rgb, 255);
    line(cx - s * 0.36f, cy + s * 0.36f, cx + s * 0.36f, cy - s * 0.36f, s * 0.2f, rgb, 255);
}

/* An arrow pointing down (dir 1) or up (dir -1). */
static void arrow(float cx, float cy, float s, int dir, uint32_t rgb) {
    line(cx, cy - dir * s * 0.45f, cx, cy + dir * s * 0.1f, s * 0.2f, rgb, 255);
    triangle(cx - s * 0.38f, cy + dir * s * 0.02f, cx + s * 0.38f, cy + dir * s * 0.02f,
             cx, cy + dir * s * 0.48f, rgb, 255);
}

static void cloud_icon(float x, float y, float s, uint32_t rgb, int a) {
    circle(x + s * 0.32f, y + s * 0.62f, s * 0.24f, rgb, a);
    circle(x + s * 0.55f, y + s * 0.46f, s * 0.32f, rgb, a);
    circle(x + s * 0.78f, y + s * 0.64f, s * 0.22f, rgb, a);
    rrect(x + s * 0.3f, y + s * 0.6f, s * 0.5f, s * 0.26f, 1, rgb, a);
}

/* ---- text ------------------------------------------------------------------ */

static FT_Library g_ft;
static FT_Face g_face;

typedef struct {
    uint32_t key;
    int16_t w, h, left, top, adv;
    uint8_t *bmp;
} glyph;
#define GLYPHS 4096
static glyph g_glyphs[GLYPHS];

int isaac_launcher_set_font(const void *data, size_t size) {
    if (!g_ft && FT_Init_FreeType(&g_ft)) return -1;
    if (g_face) { FT_Done_Face(g_face); g_face = NULL; }
    for (int i = 0; i < GLYPHS; ++i) { free(g_glyphs[i].bmp); g_glyphs[i] = (glyph){ 0 }; }
    return FT_New_Memory_Face(g_ft, data, (FT_Long)size, 0, &g_face) ? -1 : 0;
}

/* One glyph at `px` pixels, bold by emboldening the outline (the console's
 * shared font has a single weight). */
static const glyph *get_glyph(uint32_t cp, int px, int bold) {
    static glyph none;
    if (!g_face || cp > 0x1fffff || px > 127) return &none;
    uint32_t key = cp | (uint32_t)px << 21 | (uint32_t)bold << 28;
    uint32_t h = (key * 2654435761u) >> 20;
    for (int probe = 0; probe < GLYPHS; ++probe) {
        glyph *g = &g_glyphs[(h + probe) & (GLYPHS - 1)];
        if (g->key == key) return g;
        if (g->key) continue;
        g->key = key;
        if (FT_Set_Pixel_Sizes(g_face, 0, px) ||
            FT_Load_Char(g_face, cp, FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_LIGHT))
            return g;
        FT_GlyphSlot slot = g_face->glyph;
        FT_Pos strength = bold ? px * 64 / 22 : 0;
        if (bold && slot->format == FT_GLYPH_FORMAT_OUTLINE) FT_Outline_EmboldenXY(&slot->outline, strength, 0);
        if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return g;
        FT_Bitmap *b = &slot->bitmap;
        g->w = (int16_t)b->width;
        g->h = (int16_t)b->rows;
        g->left = (int16_t)slot->bitmap_left;
        g->top = (int16_t)slot->bitmap_top;
        g->adv = (int16_t)((slot->advance.x + strength + 32) >> 6);
        if (g->w && g->h && (g->bmp = malloc((size_t)g->w * g->h)))
            for (int r = 0; r < g->h; ++r) memcpy(g->bmp + r * g->w, b->buffer + r * b->pitch, (size_t)g->w);
        return g;
    }
    return &none;
}

static uint32_t utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    if (c >= 0xf0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u); p += 3; }
    else if (c >= 0xe0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
    else if (c >= 0xc0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p += 1; }
    *s = (const char *)p;
    return c;
}

enum { REG = 0, BOLD = 1 };

/* Text from `x` on the baseline `y`; `track` adds pixels between letters.
 * Returns the width. With `rgb` ~0 it only measures. */
static int text_ex(int x, int y, const char *s, int px, int bold, int track, uint32_t rgb, int a) {
    int pen = x;
    while (*s) {
        uint32_t cp = utf8_next(&s);
        const glyph *g = get_glyph(cp, px, bold);
        if (rgb != ~0u && g->bmp)
            for (int r = 0; r < g->h; ++r)
                for (int c = 0; c < g->w; ++c) {
                    int cov = g->bmp[r * g->w + c];
                    if (cov) blend(pen + g->left + c, y - g->top + r, rgb, cov * a / 255);
                }
        pen += g->adv + track;
    }
    return pen - x - (pen > x ? track : 0);
}

static int text(int x, int y, const char *s, int px, int bold, uint32_t rgb) {
    return text_ex(x, y, s, px, bold, 0, rgb, 255);
}

static int text_w(const char *s, int px, int bold, int track) {
    return text_ex(0, 0, s, px, bold, track, ~0u, 0);
}

/* Small capitals the way Steam labels its columns. */
static int label(int x, int y, const char *s, uint32_t rgb) {
    return text_ex(x, y, s, 12, BOLD, 1, rgb, 255);
}

/* Cut to `max` pixels with an ellipsis. */
static void fit(char *out, size_t cap, const char *s, int px, int bold, int max) {
    snprintf(out, cap, "%s", s);
    if (text_w(out, px, bold, 0) <= max) return;
    size_t n = strlen(out);
    while (n > 0) {
        do --n; while (n > 0 && ((unsigned char)out[n] & 0xc0) == 0x80);
        snprintf(out + n, cap - n, "\xe2\x80\xa6");
        if (text_w(out, px, bold, 0) <= max) return;
    }
}

/* Wraps on spaces inside `w`; returns the y after the last line. */
static int paragraph(int x, int y, int w, const char *s, int px, int lh, uint32_t rgb, int max_lines) {
    char line_buf[256];
    int lines = 0;
    while (*s && lines < max_lines) {
        size_t best = 0, n = 0;
        while (s[n]) {
            size_t m = n;
            while (s[m] && s[m] != ' ') ++m;
            if (m >= sizeof line_buf) break;
            memcpy(line_buf, s, m);
            line_buf[m] = 0;
            if (text_w(line_buf, px, REG, 0) > w && best) break;
            best = m;
            if (!s[m]) break;
            n = m + 1;
        }
        if (!best) best = strlen(s) < sizeof line_buf - 1 ? strlen(s) : sizeof line_buf - 1;
        memcpy(line_buf, s, best);
        line_buf[best] = 0;
        if (++lines == max_lines && s[best]) {
            char cut[256];
            fit(cut, sizeof cut, s, px, REG, w);
            snprintf(line_buf, sizeof line_buf, "%s", cut);
        }
        text(x, y, line_buf, px, REG, rgb);
        y += lh;
        s += best;
        while (*s == ' ') ++s;
    }
    return y;
}

/* A pad button as Switch hints draw it: a disc with its letter. */
static int pad_button(int x, int cy, const char *letter) {
    circle(x + 12, cy, 12, C_TEXT, 255);
    int lw = text_w(letter, 15, BOLD, 0);
    text(x + 12 - lw / 2, cy + 6, letter, 15, BOLD, C_NAV);
    return 24;
}

/* ---- the player's library art ----------------------------------------------- */
/* launcher_art.py writes it at build time from the player's own Steam library
 * cache: "ILA1", width and height (u32 LE), RGBA rows. Without it the banner is
 * drawn instead. */

typedef struct {
    int w, h;
    uint8_t *rgba;
} picture;

static picture g_hero, g_hero_blur, g_logo;
static uint32_t *g_bg;              /* the page without its state, drawn once */

static void picture_free(picture *p) {
    free(p->rgba);
    *p = (picture){ 0 };
}

static int picture_load(picture *p, const char *dir, const char *name, int max_w, int max_h) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    picture_free(p);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char hdr[12];
    int ok = 0;
    if (fread(hdr, 1, sizeof hdr, f) == sizeof hdr && !memcmp(hdr, "ILA1", 4)) {
        uint32_t w = hdr[4] | hdr[5] << 8 | hdr[6] << 16 | (uint32_t)hdr[7] << 24;
        uint32_t h = hdr[8] | hdr[9] << 8 | hdr[10] << 16 | (uint32_t)hdr[11] << 24;
        size_t n = (size_t)w * h * 4;
        if (w && h && (int)w <= max_w && (int)h <= max_h && (p->rgba = malloc(n))) {
            if (fread(p->rgba, 1, n, f) == n) {
                p->w = (int)w;
                p->h = (int)h;
                ok = 1;
            } else {
                picture_free(p);
            }
        }
    }
    fclose(f);
    return ok;
}

int isaac_launcher_load_art(const char *dir) {
    free(g_bg);                      /* the page is drawn again with the art */
    g_bg = NULL;
    return picture_load(&g_hero, dir, "hero.rgba", W, HERO_H)
         + picture_load(&g_hero_blur, dir, "hero-blur.rgba", W, 256)
         + picture_load(&g_logo, dir, "logo.rgba", ISAAC_LAUNCHER_LOGO_MAX_W, ISAAC_LAUNCHER_LOGO_MAX_H);
}

static uint32_t picture_rgb(const picture *p, int x, int y, int *alpha) {
    const uint8_t *s = p->rgba + ((size_t)y * p->w + x) * 4;
    if (alpha) *alpha = s[3];
    return (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
}

/* ---- the background, drawn once ----------------------------------------------- */

static float hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

/* Without the player's art: a dim basement glow, and the title in letters. */
static uint32_t hero_fallback(int x, int y) {
    float fy = y / (float)HERO_H;
    uint32_t c = mix(0x2c1913, 0x140d0c, fy);
    float dx = (x - 900) / 560.0f, dy = (y - 120) / 360.0f;
    float glow = clamp01(1 - sqrtf(dx * dx + dy * dy));
    c = mix(c, 0x7a4027, glow * glow * 0.75f);
    c = mix(c, 0x000000, clamp01((620 - x) / 900.0f) * 0.45f);
    float n = (hash2(x, y) - 0.5f) * 0.06f;
    return mix(c, n > 0 ? 0xffffff : 0x000000, fabsf(n));
}

static void draw_background(void) {
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            uint32_t c;
            if (y < HERO_H) {
                c = g_hero.rgba ? picture_rgb(&g_hero, x, y, NULL) : hero_fallback(x, y);
            } else {
                int dy = y - HERO_H;
                c = mix(C_PAGE_TOP, C_PAGE_BOT, dy / (float)(FOOT_TOP - HERO_H));
                /* the banner goes on under the bar, blurred, and fades into the page */
                uint32_t under = g_hero_blur.rgba
                    ? picture_rgb(&g_hero_blur, x, dy < g_hero_blur.h ? dy : g_hero_blur.h - 1, NULL)
                    : hero_fallback(x, HERO_H - 1);
                if (dy < BAR_H) c = mix(0x1b1c21, under, 0.30f);
                else c = mix(c, under, 0.16f * (1 - clamp01((dy - BAR_H) / 110.0f)));
            }
            g_px[y * g_stride + x] = pack(c);
        }
    }
    rect(0, BAR_TOP, W, 1, 0x000000, 90);
    if (g_logo.rgba) {
        /* bottom left, as the library sets a game's logo on its banner */
        int lx = 24, ly = HERO_H - 18 - g_logo.h;
        for (int y = 0; y < g_logo.h; ++y)
            for (int x = 0; x < g_logo.w; ++x) {
                int a;
                uint32_t c = picture_rgb(&g_logo, x, y, &a);
                blend(lx + x, ly + y, c, a);
            }
    } else {
        text_ex(28, HERO_H - 66, "The Binding of Isaac", 60, BOLD, 0, 0x000000, 120);
        text(24, HERO_H - 70, "The Binding of Isaac", 60, BOLD, 0xf3ece4);
        text_ex(26, HERO_H - 26, "REPENTANCE+", 26, BOLD, 6, 0x000000, 140);
        text_ex(25, HERO_H - 28, "REPENTANCE+", 26, BOLD, 6, 0xe2b464, 255);
    }

    /* the strip under the play bar: where things are, for reference */
    rrect(LEFT_X, STRIP_TOP, W - 2 * LEFT_X, STRIP_H, 3, C_STRIP, 255);
    static const char *const STRIP[] = {
        "Repentance+ v1.9.7.20",
#ifndef ISAAC_NO_STEAM
        "Steam Cloud app 250900",
#endif
        "Saves: sdmc:/switch/isaac-recomp/saves",
        "Settings: settings.ini",
        "Native port for Nintendo Switch",
    };
    int sx = LEFT_X + 22;
    for (size_t i = 0; i < sizeof STRIP / sizeof STRIP[0]; ++i)
        sx += text(sx, STRIP_TOP + 20, STRIP[i], 13, REG, C_VALUE) + 52;

    rect(0, FOOT_TOP, W, H - FOOT_TOP, C_NAV, 255);
    rect(0, FOOT_TOP, W, 1, 0x0d1117, 255);
}

/* ---- the screen --------------------------------------------------------------- */

/* The play bar's round glyphs, drawn in its grey. */
static void glyph_clock(float cx, float cy, uint32_t rgb) {
    circle(cx, cy, 10, rgb, 255);
    line(cx, cy - 6, cx, cy, 2, 0x22252b, 255);
    line(cx, cy, cx + 4.5f, cy + 3, 2, 0x22252b, 255);
}

static void glyph_save(float cx, float cy, uint32_t rgb) {
    rrect(cx - 9, cy - 9, 18, 18, 2.5f, rgb, 255);
    rect((int)cx - 5, (int)cy - 9, 10, 6, 0x22252b, 255);
    rrect(cx - 5, cy + 1, 10, 6, 1, 0x22252b, 255);
}

static void glyph_files(float cx, float cy, uint32_t rgb) {
    rrect(cx - 10, cy - 7, 9, 4, 1.5f, rgb, 255);
    rrect(cx - 10, cy - 5, 20, 14, 2, rgb, 255);
}

static void glyph_cloud(float cx, float cy, uint32_t rgb) {
    circle(cx, cy, 10.5f, rgb, 255);
    check(cx, cy + 0.5f, 10, 0x22252b);
}

static void glyph_cloud_bad(float cx, float cy, uint32_t rgb) {
    circle(cx, cy, 10.5f, C_BAD, 255);
    cross(cx, cy, 9, 0x22252b);
    (void)rgb;
}

static void glyph_cloud_wait(float cx, float cy, uint32_t rgb) {
    circle(cx, cy, 10.5f, rgb, 255);
    circle(cx, cy, 2, 0x22252b, 255);
    circle(cx - 5, cy, 2, 0x22252b, 255);
    circle(cx + 5, cy, 2, 0x22252b, 255);
}

/* One column of the play bar: a glyph, the label over the value. Returns its width. */
static int stat(int x, void (*glyph)(float, float, uint32_t), const char *lab, const char *value,
                uint32_t value_rgb) {
    int gx = 0;
    if (glyph) {
        glyph(x + 11, BAR_TOP + 35, 0x8f949a);
        gx = 34;
    }
    int lw = text_ex(x + gx, BAR_TOP + 31, lab, 13, REG, 1, C_LABEL, 255);
    int vw = text(x + gx, BAR_TOP + 50, value, 13, REG, value_rgb);
    return gx + (lw > vw ? lw : vw);
}

static void meter(int x, int y, int w, int h, float frac, uint32_t rgb) {
    rrect(x, y, w, h, h / 2.0f, C_METER_BG, 255);
    if (frac > 0) rrect(x, y, w * clamp01(frac) < h ? h : w * clamp01(frac), h, h / 2.0f, rgb, 255);
}

static void files_value(const isaac_launcher_view *v, char *out, size_t cap, uint32_t *rgb) {
    if (v->files == ISAAC_FILES_BAD) {
        snprintf(out, cap, "%s", v->files_summary);
        *rgb = C_BAD;
    } else if (v->files == ISAAC_FILES_OK && v->files_total) {
        snprintf(out, cap, "%d/%d", v->files_found, v->files_total);
        *rgb = C_VALUE;
    } else {
        snprintf(out, cap, "%s", v->files_summary[0] ? v->files_summary : "Not checked");
        *rgb = C_VALUE;
    }
}

#ifndef ISAAC_NO_STEAM
static const char *const STEP_NAMES[ISAAC_LAUNCHER_STEPS] = {
    "Steam sign-in", "System clock", "Connect to Steam", "Sign in", "Game on this account", "Compare saves",
};

static const char *slot_text(int status, int phase, uint32_t *rgb) {
    switch (status) {
    case ISAAC_SYNC_SLOT_SAME: *rgb = C_OK; return "Up to date";
    case ISAAC_SYNC_SLOT_DOWNLOADED: *rgb = C_ACCENT; return "Downloaded";
    case ISAAC_SYNC_SLOT_UPLOAD: *rgb = C_WARN; return "Uploads on exit";
    case ISAAC_SYNC_SLOT_LOCAL_ONLY: *rgb = C_TEXT2; return "On this console";
    case ISAAC_SYNC_SLOT_FAILED: *rgb = C_BAD; return "Download failed";
    case ISAAC_SYNC_SLOT_EMPTY: *rgb = C_DIM; return "Empty";
    }
    *rgb = C_DIM;
    return phase == ISAAC_LAUNCHER_SYNCING ? "Checking\xe2\x80\xa6" : "Not checked";
}

static void slot_icon(float cx, float cy, int status, int phase, float t) {
    uint32_t rgb;
    slot_text(status, phase, &rgb);
    switch (status) {
    case ISAAC_SYNC_SLOT_SAME: check(cx, cy, 12, rgb); break;
    case ISAAC_SYNC_SLOT_DOWNLOADED: arrow(cx, cy, 13, 1, rgb); break;
    case ISAAC_SYNC_SLOT_UPLOAD: arrow(cx, cy, 13, -1, rgb); break;
    case ISAAC_SYNC_SLOT_FAILED: cross(cx, cy, 12, rgb); break;
    case ISAAC_SYNC_SLOT_LOCAL_ONLY: circle(cx, cy, 3.5f, rgb, 255); break;
    case ISAAC_SYNC_SLOT_EMPTY: line(cx - 5, cy, cx + 5, cy, 2, rgb, 255); break;
    default:
        if (phase == ISAAC_LAUNCHER_SYNCING) spinner(cx, cy, 6, t, C_DIM);
        else line(cx - 5, cy, cx + 5, cy, 2, rgb, 255);
    }
}
#endif /* !ISAAC_NO_STEAM */

/* The account, at the right of the play bar where Steam keeps its buttons. */
static void draw_account(const isaac_launcher_view *v) {
#ifdef ISAAC_NO_STEAM
    const char *who = "Offline build";
    int signed_in = 0;
#else
    const char *who = v->account[0] ? v->account : "Not signed in";
    int signed_in = v->account[0] != 0;
#endif
    int tw = text_w(who, 13, REG, 0), bw = tw + 58, bx = W - 20 - bw, by = BAR_TOP + 17;
    rrect(bx, by, bw, 36, 2, C_ICON_BTN, 255);
    rrect_grad(bx + 7, by + 6, 24, 24, 2, signed_in ? 0x2f6fa8 : 0x4a5361, signed_in ? 0x1a3c62 : 0x343a44, 1, 255);
    circle(bx + 19, by + 15, 4.5f, 0xb7d4ef, signed_in ? 255 : 120);
    rrect(bx + 11, by + 21, 16, 7, 3.5f, 0xb7d4ef, signed_in ? 255 : 120);
    circle(bx + 30, by + 29, 3.5f, signed_in ? 0x57cbde : 0x6f7a85, 255);
    text(bx + 42, by + 23, who, 13, REG, signed_in ? C_TEXT : C_VALUE);
}

static void draw_play_bar(const isaac_launcher_view *v) {
    const float bx = 20, by = BAR_TOP + 12, bw = 164, bh = 46;
    if (v->files == ISAAC_FILES_BAD) {
        rrect(bx, by, bw, bh, 2, C_BTN, 255);
        triangle(bx + 46, by + 15, bx + 46, by + 31, bx + 59, by + 23, C_VALUE, 255);
        text_ex(bx + 70, by + 31, "PLAY", 20, REG, 1, C_VALUE, 255);
    } else if (v->phase == ISAAC_LAUNCHER_LAUNCHING) {
        rrect_grad(bx, by, bw, bh, 2, mix(C_GREEN_L, 0x000000, 0.25f), mix(C_GREEN_R, 0x000000, 0.25f), 0, 255);
        spinner(bx + 30, by + bh / 2, 8, v->t, 0xffffff);
        text_ex(bx + 48, by + 30, "LAUNCHING", 16, REG, 1, 0xffffff, 255);
    } else if (v->phase != ISAAC_LAUNCHER_SYNCING) {
        rrect_grad(bx, by, bw, bh, 2, C_GREEN_L, C_GREEN_R, 0, 255);
        triangle(bx + 46, by + 15, bx + 46, by + 31, bx + 59, by + 23, 0xffffff, 255);
        text_ex(bx + 70, by + 31, "PLAY", 20, REG, 1, 0xffffff, 255);
    } else {
        rrect(bx, by, bw, bh, 2, C_BTN, 255);
        spinner(bx + 30, by + bh / 2, 8, v->t, C_TEXT2);
        text_ex(bx + 48, by + 30, "SYNCING", 16, REG, 1, C_TEXT2, 255);
    }

    int x = 212;
    const int gap = 40;
    char value[64];
    uint32_t rgb;
#ifndef ISAAC_NO_STEAM
    const char *st;
    switch (v->phase) {
    case ISAAC_LAUNCHER_SYNCING: st = v->conflict ? "Sync conflict" : "Syncing\xe2\x80\xa6"; rgb = v->conflict ? C_WARN : C_VALUE; break;
    case ISAAC_LAUNCHER_FAILED: st = "Unable to sync"; rgb = C_BAD; break;
    case ISAAC_LAUNCHER_OFF: st = "Off"; rgb = C_VALUE; break;
    case ISAAC_LAUNCHER_SIGNED_OUT: st = "Not signed in"; rgb = C_VALUE; break;
    default: st = "Up to date"; rgb = C_VALUE;
    }
    x += stat(x, v->phase == ISAAC_LAUNCHER_FAILED ? glyph_cloud_bad
                 : v->phase == ISAAC_LAUNCHER_DONE || v->phase == ISAAC_LAUNCHER_LAUNCHING ? glyph_cloud
                 : glyph_cloud_wait, "CLOUD STATUS", st, rgb) + gap;
#endif
    x += stat(x, glyph_clock, "LAST PLAYED", v->last_played[0] ? v->last_played : "Never", C_VALUE) + gap;
#ifndef ISAAC_NO_STEAM
    int down = 0, up = 0, same = 0, failed = 0, known = 0;
    for (int i = 0; i < ISAAC_STEAMSYNC_SLOTS; ++i) {
        int s = v->slot[i];
        if (s != ISAAC_LAUNCHER_SLOT_PENDING) ++known;
        down += s == ISAAC_SYNC_SLOT_DOWNLOADED;
        up += s == ISAAC_SYNC_SLOT_UPLOAD;
        same += s == ISAAC_SYNC_SLOT_SAME;
        failed += s == ISAAC_SYNC_SLOT_FAILED;
    }
    rgb = C_VALUE;
    if (!known) snprintf(value, sizeof value, "%s", v->phase == ISAAC_LAUNCHER_SYNCING ? "Waiting for Steam" : "On this console");
    else if (!down && !up && !failed) snprintf(value, sizeof value, "%d in sync", same);
    else {
        int n = 0;
        value[0] = 0;
        if (down) n += snprintf(value + n, sizeof value - n, "%d downloaded", down);
        if (up) n += snprintf(value + n, sizeof value - n, "%s%d to upload", n ? ", " : "", up);
        if (failed) { snprintf(value + n, sizeof value - n, "%s%d failed", n ? ", " : "", failed); rgb = C_BAD; }
    }
    x += stat(x, glyph_save, "SAVE FILES", value, rgb) + gap;
#else
    x += stat(x, glyph_save, "SAVE FILES", "On this console", C_VALUE) + gap;
#endif
    files_value(v, value, sizeof value, &rgb);
    int w = stat(x, glyph_files, "GAME FILES", value, rgb);
    if (v->files == ISAAC_FILES_OK && v->files_total) {
        int vw = text_w(value, 13, REG, 0);
        meter(x + 34 + vw + 10, BAR_TOP + 44, 80, 5, v->files_found / (float)v->files_total, C_METER);
        (void)w;
    }
    draw_account(v);
}

/* A panel with Steam's blue head. Returns the y its body starts at. */
static int feature_panel(int x, int y, int w, int h, const char *title) {
    rrect_grad(x, y, w, h, 3, C_FEAT_TOP, C_FEAT_BOT, 1, 255);
    rrect(x, y, w, 28, 3, C_FEAT_HEAD, 255);
    rect(x, y + 25, w, 3, C_FEAT_HEAD, 255);
    text_ex(x + 14, y + 19, title, 12, BOLD, 1, 0xffffff, 255);
    return y + 28;
}

/* A panel of the right column, as Steam's Friends and Achievements. */
static int side_panel(int x, int y, int w, int h, const char *title) {
    rrect_grad(x, y, w, h, 3, C_SIDE_TOP, C_SIDE_BOT, 1, 255);
    text_ex(x + 16, y + 26, title, 12, BOLD, 1, C_SIDE_HEAD, 255);
    return y + 38;
}

/* A button inside a panel, with the pad button that presses it. */
static int note_button(int x, int y, const char *key, const char *what, int primary) {
    int tw = text_w(what, 13, REG, 0), bw = tw + 52;
    rrect(x, y, bw, 30, 2, primary ? C_BTN_BLUE : C_BTN, 255);
    circle(x + 20, y + 15, 9, 0xffffff, 230);
    int kw = text_w(key, 11, BOLD, 0);
    text(x + 20 - kw / 2, y + 19, key, 11, BOLD, primary ? C_BTN_BLUE : C_BTN);
    text(x + 36, y + 20, what, 13, REG, 0xeef1f3);
    return bw;
}

/* What needs the player's attention, in Steam's blue-edged notice. Returns its
 * height (0 when there is nothing to say). */
static int draw_notice(const isaac_launcher_view *v, int x, int y, int w) {
    const char *title = NULL, *body = NULL;
    const char *key = NULL, *what = NULL;
    uint32_t edge = C_NOTE_EDGE;
    if (v->files == ISAAC_FILES_BAD) {
        title = "The game's files are not complete";
        body = v->files_detail;
        edge = 0x7a2a26;
    }
#ifndef ISAAC_NO_STEAM
    else if (v->phase == ISAAC_LAUNCHER_FAILED && v->error[0]) {
        title = "Steam Cloud could not sync your saves";
        body = v->error;
        key = "Y";
        what = "Retry sync";
        edge = 0x7a2a26;
    } else if (v->phase == ISAAC_LAUNCHER_SIGNED_OUT) {
        title = "Sign in to Steam to sync your saves";
        body = v->error;
    } else if (v->phase == ISAAC_LAUNCHER_OFF && v->error[0]) {
        title = "Steam Cloud sync is off";
        body = v->error;
    } else if (v->phase == ISAAC_LAUNCHER_DONE && v->error[0]) {
        title = "Synced, with a warning";
        body = v->error;
        edge = 0x7a5a1a;
    }
    if (v->account_action == ISAAC_ACCOUNT_SIGN_IN && v->phase != ISAAC_LAUNCHER_FAILED) {
        key = "X";
        what = "Sign in";
    }
#endif
    if (!title) return 0;
    const int h = key ? 124 : 84;
    rrect(x, y, w, h, 3, edge, 255);
    rrect_grad(x + 1, y + 1, w - 2, h - 2, 2, C_NOTE_TOP, C_NOTE_BOT, 1, 255);
    text(x + 18, y + 27, title, 15, REG, 0xcccccc);
    paragraph(x + 18, y + 49, w - 36, body ? body : "", 13, 18, 0x929799, 2);
    if (key) note_button(x + 18, y + h - 44, key, what, 1);
    return h;
}

#ifdef ISAAC_NO_STEAM
const char *isaac_switch_game_files_label(void);   /* native_switch.c */

/* A build without Steam (build_native.py --no-steam): only the files to report. */
static void draw_left(const isaac_launcher_view *v) {
    int x = LEFT_X, y = BODY_TOP, w = LEFT_W;
    int nh = draw_notice(v, x, y, w);
    if (nh) y += nh + 12;
    int by = feature_panel(x, y, w, 132, "ON THIS CONSOLE");
    text(x + 16, by + 30, "Game files", 14, BOLD, C_TEXT);
    text(x + 150, by + 30, isaac_switch_game_files_label(), 14, REG, C_TEXT2);
    text(x + 16, by + 56, "Saves", 14, BOLD, C_TEXT);
    text(x + 150, by + 56, "sdmc:/switch/isaac-recomp/saves", 14, REG, C_TEXT2);
    text(x + 16, by + 86, "This build keeps everything on the SD card and does not use the network.", 13, REG, C_DIM);
}
#else
static void draw_left(const isaac_launcher_view *v) {
    int x = LEFT_X, y = BODY_TOP, w = LEFT_W;
    int nh = draw_notice(v, x, y, w);
    if (nh) y += nh + 12;
    /* under a notice the steps go in two columns, so all six still show */
    int cols = nh ? 2 : 1, per = (ISAAC_LAUNCHER_STEPS + cols - 1) / cols, row = nh ? 22 : 24;
    int h = 28 + (nh ? 12 : 16) * 2 + row * per;
    if (h > FOOT_TOP - 12 - y) h = FOOT_TOP - 12 - y;
    int by = feature_panel(x, y, w, h, "STEAM CLOUD SYNC");
    int top = by + (nh ? 12 : 16) + row - 6, cw = w / cols;
    for (int i = 0; i < ISAAC_LAUNCHER_STEPS; ++i) {
        int col = i / per, ry = top + (i % per) * row, s = v->step[i], ox = x + col * cw;
        float cx = ox + 26, cy = ry - 5;
        switch (s) {
        case ISAAC_STEP_RUN: spinner(cx, cy, 6, v->t, C_ACCENT); break;
        case ISAAC_STEP_OK: check(cx, cy, 12, C_OK); break;
        case ISAAC_STEP_FAIL: cross(cx, cy, 12, C_BAD); break;
        case ISAAC_STEP_WARN: circle(cx, cy, 4.5f, C_WARN, 255); break;
        default: circle(cx, cy, 3, 0x46525f, 255);
        }
        uint32_t c = s == ISAAC_STEP_WAIT || s == ISAAC_STEP_SKIP ? C_DIM : s == ISAAC_STEP_FAIL ? C_BAD : 0xcccccc;
        int nw = text(ox + 44, ry, STEP_NAMES[i], 14, s == ISAAC_STEP_RUN ? BOLD : REG, c);
        char d[80];
        fit(d, sizeof d, v->step_detail[i], 13, REG, cw - 44 - nw - 32);
        text(ox + cw - 16 - text_w(d, 13, REG, 0), ry, d, 13, REG, 0x929799);
    }
}
#endif

static void draw_right(const isaac_launcher_view *v) {
    const int x = RIGHT_X, w = RIGHT_W;
    int y = BODY_TOP;
#ifndef ISAAC_NO_STEAM
    const int sh = 150;
    int by = side_panel(x, y, w, sh, "SAVE SLOTS");
    const int c1 = x + 86, c2 = x + 240;
    text(c1, by + 6, "Progress", 12, REG, C_VALUE);
    text(c2, by + 6, "Run in progress", 12, REG, C_VALUE);
    for (int r = 0; r < 3; ++r) {
        int ry = by + 34 + r * 28;
        char name[16];
        snprintf(name, sizeof name, "Slot %d", r + 1);
        text(x + 16, ry, name, 14, REG, 0xcacbcd);
        for (int k = 0; k < 2; ++k) {
            int s = v->slot[r + 3 * k], cx = k ? c2 : c1;
            uint32_t rgb;
            const char *t = slot_text(s, v->phase, &rgb);
            slot_icon(cx + 7, ry - 5, s, v->phase, v->t);
            text(cx + 21, ry, t, 13, REG, s == ISAAC_LAUNCHER_SLOT_PENDING || s == ISAAC_SYNC_SLOT_EMPTY ? C_DIM : 0xcacbcd);
        }
    }
    y += sh + 12;
#endif
    int h = FOOT_TOP - 12 - y < 116 ? FOOT_TOP - 12 - y : 116;
    int by2 = side_panel(x, y, w, h, "GAME FILES");
    char line1[96];
    if (v->files == ISAAC_FILES_OK && v->files_total) {
        snprintf(line1, sizeof line1, "All %d files found", v->files_total);
        text(x + 16, by2 + 10, line1, 14, REG, 0xcacbcd);
        text(x + w - 16 - text_w("(100%)", 14, REG, 0), by2 + 10, "(100%)", 14, REG, C_VALUE);
        meter(x + 16, by2 + 22, w - 32, 8, 1, C_BLUE);
    } else if (v->files == ISAAC_FILES_BAD) {
        int found = v->files_total - v->files_found;
        (void)found;
        text(x + 16, by2 + 10, v->files_summary, 14, REG, 0xffb3ab);
        meter(x + 16, by2 + 22, w - 32, 8, v->files_total ? v->files_found / (float)v->files_total : 0, C_BAD);
    } else {
        text(x + 16, by2 + 10, v->files_summary[0] ? v->files_summary : "Not checked", 14, REG, C_VALUE);
    }
    if (h >= 110) paragraph(x + 16, by2 + 56, w - 32, "Checked against this build's list before every start.", 12, 16,
                          C_DIM, 2);
}

static void draw_footer(const isaac_launcher_view *v) {
    int cy = FOOT_TOP + 20;
    char act[160];
    fit(act, sizeof act, v->activity, 13, REG, 600);
    text(LEFT_X, cy + 5, act, 13, REG, C_VALUE);
    int x = W - 20;
    struct { const char *key, *what; int on; } hints[] = {
        { "+", "Exit", 1 },
#ifndef ISAAC_NO_STEAM
        { "Y", "Retry sync", v->phase == ISAAC_LAUNCHER_FAILED },
        { "X", v->account_action == ISAAC_ACCOUNT_SIGN_IN ? "Sign in" : "Sign out",
          v->account_action != ISAAC_ACCOUNT_NONE },
#endif
        { "A", v->phase == ISAAC_LAUNCHER_FAILED ? "Play anyway" : "Play",
          v->files != ISAAC_FILES_BAD && v->phase != ISAAC_LAUNCHER_SYNCING && v->phase != ISAAC_LAUNCHER_LAUNCHING },
    };
    for (size_t i = 0; i < sizeof hints / sizeof hints[0]; ++i) {
        if (!hints[i].on) continue;
        int tw = text_w(hints[i].what, 15, REG, 0);
        x -= tw;
        text(x, cy + 6, hints[i].what, 15, REG, C_TEXT);
        x -= 32;
        pad_button(x, cy, hints[i].key);
        x -= 28;
    }
}

#ifndef ISAAC_NO_STEAM
static void draw_conflict(const isaac_launcher_view *v) {
    rect(0, 0, W, H, 0x000000, 170);
    const int dw = 760, dh = 420, dx = (W - dw) / 2, dy = (H - dh) / 2;
    rrect(dx - 1, dy - 1, dw + 2, dh + 2, 7, 0x000000, 160);
    rrect_grad(dx, dy, dw, dh, 6, 0x2b3240, 0x1d2129, 1, 255);
    cloud_icon(dx + 32, dy + 28, 34, C_WARN, 255);
    text(dx + 78, dy + 56, "Steam Cloud Sync Conflict", 26, BOLD, 0xffffff);
    char body[256];
    snprintf(body, sizeof body,
             "%s changed both on this console and on Steam Cloud since the last sync. "
             "Which copy do you want to keep?", v->conflict_slot);
    paragraph(dx + 34, dy + 104, dw - 68, body, 16, 23, C_TEXT2, 3);

    const int cw = (dw - 34 * 2 - 24) / 2, ch = 150, cyy = dy + 170;
    for (int k = 0; k < 2; ++k) {
        int cx = dx + 34 + k * (cw + 24), sel = v->conflict_choice == k;
        rrect(cx, cyy, cw, ch, 4, sel ? 0x34465c : 0x232832, 255);
        if (sel) rrect_line(cx - 3, cyy - 3, cw + 6, ch + 6, 6, 3, C_BLUE, 255);
        if (k) cloud_icon(cx + 22, cyy + 22, 36, sel ? C_ACCENT : C_TEXT2, 255);
        else {
            /* a console: the screen between two joy-con */
            rrect(cx + 22, cyy + 30, 8, 24, 3, sel ? 0x00c3e3 : C_TEXT2, 255);
            rrect(cx + 31, cyy + 30, 20, 24, 2, sel ? 0xdcdedf : C_TEXT2, 255);
            rrect(cx + 52, cyy + 30, 8, 24, 3, sel ? 0xff4554 : C_TEXT2, 255);
        }
        text(cx + 74, cyy + 50, k ? "Steam Cloud" : "This console", 20, BOLD, sel ? 0xffffff : C_TEXT);
        label(cx + 22, cyy + 94, "LAST MODIFIED", C_DIM);
        text(cx + 22, cyy + 122, k ? v->conflict_cloud : v->conflict_local, 18, REG, C_TEXT);
    }
    paragraph(dx + 34, dy + dh - 46, 400, "The other copy is kept in save_backups on the SD card.", 13, 17, C_DIM, 2);
    int x = dx + dw - 34, cy = dy + dh - 50;
    x -= text_w("Keep this copy", 16, REG, 0);
    text(x, cy + 6, "Keep this copy", 16, REG, C_TEXT);
    pad_button(x - 32, cy, "A");
}

/* The hints at the foot of a dialog, right to left from `x`. */
static int dialog_hint(int x, int cy, const char *key, const char *what) {
    x -= text_w(what, 16, REG, 0);
    text(x, cy + 6, what, 16, REG, C_TEXT);
    x -= 32;
    pad_button(x, cy, key);
    return x - 28;
}

static void draw_signin(const isaac_launcher_view *v) {
    rect(0, 0, W, H, 0x000000, 170);
    const int dw = 900, dh = 480, dx = (W - dw) / 2, dy = (H - dh) / 2;
    rrect(dx - 1, dy - 1, dw + 2, dh + 2, 7, 0x000000, 160);
    rrect_grad(dx, dy, dw, dh, 6, 0x2b3240, 0x1d2129, 1, 255);
    cloud_icon(dx + 32, dy + 28, 34, C_ACCENT, 255);
    text(dx + 78, dy + 56, "Sign in to Steam", 26, BOLD, 0xffffff);

    /* the code on the right, with the quiet zone a scanner wants */
    const int box = 344, bx = dx + dw - 34 - box, by = dy + 76;
    if (v->signin == ISAAC_SIGNIN_SCAN && v->qr_size > 0) {
        rrect(bx, by, box, box, 4, 0xffffff, 255);
        int scale = box / (v->qr_size + 8);
        int side = scale * v->qr_size, qx = bx + (box - side) / 2, qy = by + (box - side) / 2;
        for (int r = 0; r < v->qr_size; ++r)
            for (int c = 0; c < v->qr_size; ++c)
                if (v->qr[r * v->qr_size + c]) rect(qx + c * scale, qy + r * scale, scale, scale, 0x000000, 255);
    } else {
        rrect(bx, by, box, box, 4, 0x232832, 255);
        if (v->signin == ISAAC_SIGNIN_WAIT) spinner(bx + box / 2.0f, by + box / 2.0f, 22, v->t, C_TEXT2);
        else cross(bx + box / 2.0f, by + box / 2.0f, 44, C_BAD);
    }

    /* the steps on the left */
    static const char *const STEPS[] = {
        "Open the Steam app on your phone.",
        "Use its QR sign-in (Steam Guard) to scan this code.",
        "Approve the sign-in for Isaac on Switch.",
    };
    const int lx = dx + 34, lw = bx - lx - 30;
    int y = dy + 108;
    for (int i = 0; i < 3; ++i) {
        char n[2] = { (char)('1' + i), 0 };
        circle(lx + 13, y - 6, 13, C_BLUE, 255);
        text(lx + 13 - text_w(n, 15, BOLD, 0) / 2, y, n, 15, BOLD, 0xffffff);
        y = paragraph(lx + 38, y, lw - 38, STEPS[i], 17, 23, C_TEXT, 3) + 16;
    }
    y += 4;
    if (v->signin == ISAAC_SIGNIN_FAILED) {
        rrect(lx, y - 20, lw, 66, 3, 0x7a2a26, 255);
        rrect(lx + 1, y - 19, lw - 2, 64, 2, 0x2b2226, 255);
        paragraph(lx + 12, y, lw - 24, v->signin_error, 14, 18, C_TEXT2, 3);
    } else {
        spinner(lx + 12, y - 5, 8, v->t, C_ACCENT);
        text(lx + 30, y, v->signin == ISAAC_SIGNIN_WAIT ? "Asking Steam for a code\xe2\x80\xa6"
                                                        : "Waiting for your phone\xe2\x80\xa6", 16, REG, C_TEXT2);
    }
    paragraph(lx, dy + dh - 92, lw, "The sign-in stays on the SD card. Sign out here at any time, or remove "
              "the device in Steam's security settings.", 13, 17, C_DIM, 3);

    int x = dx + dw - 34, cy = dy + dh - 30;
    x = dialog_hint(x, cy, "B", "Cancel");
    if (v->signin == ISAAC_SIGNIN_FAILED) dialog_hint(x, cy, "Y", "Try again");
}

static void draw_signout(const isaac_launcher_view *v) {
    rect(0, 0, W, H, 0x000000, 170);
    const int dw = 680, dh = 270, dx = (W - dw) / 2, dy = (H - dh) / 2;
    rrect(dx - 1, dy - 1, dw + 2, dh + 2, 7, 0x000000, 160);
    rrect_grad(dx, dy, dw, dh, 6, 0x2b3240, 0x1d2129, 1, 255);
    cloud_icon(dx + 32, dy + 28, 34, C_WARN, 255);
    text(dx + 78, dy + 56, "Sign out of Steam?", 26, BOLD, 0xffffff);
    paragraph(dx + 34, dy + 104, dw - 68, "This console forgets its sign-in and the session ends on Steam too. "
              "Your saves stay on the SD card, but they stop syncing until you sign in again.",
              16, 23, C_TEXT2, 4);
    int x = dx + dw - 34, cy = dy + dh - 34;
    if (v->signout == ISAAC_SIGNOUT_BUSY) {
        int tw = text_w("Signing out\xe2\x80\xa6", 16, REG, 0);
        text(x - tw, cy + 6, "Signing out\xe2\x80\xa6", 16, REG, C_TEXT2);
        spinner(x - tw - 18, cy, 8, v->t, C_ACCENT);
    } else {
        x = dialog_hint(x, cy, "B", "Cancel");
        dialog_hint(x, cy, "A", "Sign out");
    }
}
#endif /* !ISAAC_NO_STEAM */

void isaac_launcher_release(void) {
    free(g_bg);
    g_bg = NULL;
    picture_free(&g_hero);
    picture_free(&g_hero_blur);
    picture_free(&g_logo);
    for (int i = 0; i < GLYPHS; ++i) { free(g_glyphs[i].bmp); g_glyphs[i] = (glyph){ 0 }; }
    if (g_face) { FT_Done_Face(g_face); g_face = NULL; }
    if (g_ft) { FT_Done_FreeType(g_ft); g_ft = NULL; }
}

void isaac_launcher_draw(uint32_t *pixels, int stride, const isaac_launcher_view *v) {
    if (!g_bg && (g_bg = malloc((size_t)W * H * 4))) {
        g_px = g_bg;
        g_stride = W;
        g_cw = W;
        g_ch = H;
        draw_background();
    }
    for (int y = 0; y < H; ++y) {
        if (g_bg) memcpy(pixels + (size_t)y * stride, g_bg + (size_t)y * W, (size_t)W * 4);
        else for (int x = 0; x < W; ++x) pixels[(size_t)y * stride + x] = pack(C_PAGE_TOP);
    }
    g_px = pixels;
    g_stride = stride;
    g_cw = W;
    g_ch = H;
    draw_play_bar(v);
    draw_left(v);
    draw_right(v);
    draw_footer(v);
#ifndef ISAAC_NO_STEAM
    if (v->conflict) draw_conflict(v);
    else if (v->signin != ISAAC_SIGNIN_NONE) draw_signin(v);
    else if (v->signout != ISAAC_SIGNOUT_NONE) draw_signout(v);
#endif
}

/* ---- the in-game Steam Cloud panel -------------------------------------------- */
/* Drawn into its own small buffer, which the GL side lays over the game. Pixels
 * the panel does not cover stay transparent (alpha 0). */
#ifndef ISAAC_NO_STEAM
void isaac_panel_draw(uint32_t *pixels, const isaac_panel_view *v) {
    const int pw = ISAAC_PANEL_W, ph = ISAAC_PANEL_H;
    memset(pixels, 0, (size_t)pw * ph * 4);
    g_px = pixels;
    g_stride = pw;
    g_cw = pw;
    g_ch = ph;
    rrect_grad(0, 0, pw, ph, 8, 0x2b3240, 0x1d2129, 1, 255);
    rrect_line(0, 0, pw, ph, 8, 1, 0x3a4b5e, 255);
    cloud_icon(26, 22, 30, C_ACCENT, 255);
    text(68, 48, "Steam Cloud", 24, BOLD, 0xffffff);
    if (v->account[0]) {
        int aw = text_w(v->account, 15, REG, 0);
        text(pw - 26 - aw, 46, v->account, 15, REG, C_TEXT2);
    }
    rect(26, 70, pw - 52, 1, 0x3a4b5e, 255);

    /* the state: an icon and a headline, the reason under it */
    float cx = 42, cy = 112;
    switch (v->state) {
    case ISAAC_PANEL_BUSY: spinner(cx, cy, 12, v->t, C_ACCENT); break;
    case ISAAC_PANEL_DONE: circle(cx, cy, 13, C_OK, 255); check(cx, cy, 13, 0xffffff); break;
    case ISAAC_PANEL_FAILED: circle(cx, cy, 13, C_BAD, 255); cross(cx, cy, 13, 0xffffff); break;
    case ISAAC_PANEL_UNAVAILABLE: circle(cx, cy, 13, C_WARN, 255); cross(cx, cy, 13, 0x1d2129); break;
    default: cloud_icon(cx - 14, cy - 13, 28, C_TEXT2, 255); break;
    }
    char head[160];
    fit(head, sizeof head, v->message, 19, BOLD, pw - 70 - 26);
    text(70, cy + 7, head, 19, BOLD, v->state == ISAAC_PANEL_FAILED ? 0xffb3ab : C_TEXT);
    paragraph(70, cy + 34, pw - 70 - 26, v->detail, 15, 21, C_TEXT2, 3);

    /* upload at exit */
    int ry = 214;
    rrect(26, ry, pw - 52, 40, 4, 0x232832, 255);
    text(42, ry + 26, "Upload when the game closes", 16, REG, C_TEXT);
    const char *onoff = v->auto_upload ? "ON" : "OFF";
    int ow = text_w(onoff, 14, BOLD, 1) + 22;
    rrect(pw - 42 - ow, ry + 9, ow, 22, 11, v->auto_upload ? C_GREEN_R : 0x4a5361, 255);
    text_ex(pw - 42 - ow + 11, ry + 25, onoff, 14, BOLD, 1, 0xffffff, 255);

    /* the buttons, right to left */
    int x = pw - 26, fy = ph - 22;
    x = dialog_hint(x, fy, "B", "Close");
    x = dialog_hint(x, fy, "X", v->auto_upload ? "Don't upload at exit" : "Upload at exit");
    if (v->state != ISAAC_PANEL_BUSY && v->state != ISAAC_PANEL_UNAVAILABLE)
        dialog_hint(x, fy, "A", "Upload now");
    g_cw = W;
    g_ch = H;
}
#endif
#endif
