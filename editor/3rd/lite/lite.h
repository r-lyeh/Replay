// Copyright (c) 2020 rxi
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of
// this software and associated documentation files (the "Software"), to deal in
// the Software without restriction, including without limitation the rights to
// use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
// of the Software, and to permit persons to whom the Software is furnished to do
// so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// [doc] https://rxi.github.io/lite_an_implementation_overview.html
// [chg] differences from https://github.com/rxi/lite listed below:
//
// a) amalgamated as single-file source.
// b) platform agnostic now (no more specific SDL calls; tested with GLFW backend).
// c) specific `lt_` platform bits have been moved out to an external file (lite_sys.h)
// d) lua, stb-truetype and lite_sys headers *must be included* beforehand.
// e) embeddable: reverted loop handler from framework to library mode. see: lt_init/lt_tick
// f) data folders reorganized as data/themes, data/languages/ and data/plugins/.
// g) DATADIR path can be specified now and no longer forced to be EXEDIR/data/.
// h) packaged with a bunch of handy plugins from https://github.com/rxi/lite-plugins
// i) packaged with all color themes from https://github.com/rxi/lite-colors
// j) merged a few pending PRs and pending fixes from original repo.
// k) Lua sources fixed for Lua >= 5.2
//
// All contributions released under same MIT licensing terms than original code.
// - rlyeh.

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#ifndef S_ISDIR
#define S_ISDIR(mode) (((mode) & S_IFMT) == S_IFDIR)
#endif

#ifndef S_ISREG
#define S_ISREG(mode) (((mode) & S_IFMT) == S_IFREG)
#endif

// ----------------------------------------------------------------------------
// lite/api.h

#define API_TYPE_FONT "Font"
#define API_TYPE_IMAGE "Image" //< Replay: renderer.image.load(path)

// ----------------------------------------------------------------------------
// lite/renderer.h

typedef struct RenImage RenImage;
typedef struct RenFont RenFont;

typedef struct { uint8_t b, g, r, a; } RenColor;
//typedef struct { int x, y, width, height; } RenRect;
typedef lt_rect RenRect;


void ren_init(void *win);
void ren_update_rects(RenRect *rects, int count);
void ren_set_clip_rect(RenRect rect);
void ren_get_size(int *x, int *y);

RenImage* ren_new_image(int width, int height);
void ren_free_image(RenImage *image);

RenFont* ren_load_font(const char *filename, float size);
void ren_free_font(RenFont *font);
void ren_set_font_tab_width(RenFont *font, int n);
int ren_get_font_tab_width(RenFont *font);
int ren_get_font_width(RenFont *font, const char *text);
int ren_get_font_height(RenFont *font);

void ren_draw_rect(RenRect rect, RenColor color);
void ren_clear_rect(RenRect rect); //< Replay: transparent (a hole: renderer.clear_rect)
void ren_draw_line(float x1, float y1, float x2, float y2, float width, RenColor color); //< Replay: lines
void ren_draw_polyline(const float *pts, int n, float width, RenColor color); //< Replay: a stroke of joined lines
void ren_draw_polyline2(const float *pts, int n, float width, RenColor color, RenColor color2); //< Replay: ...its colour blending start -> end
void ren_draw_image(RenImage *image, RenRect *sub, int x, int y, RenColor color);
void ren_blit_image(RenImage *image, RenRect sub, RenRect dst, RenColor color); //< Replay: a part of an image (sub; width 0: all of it) scaled into dst (nearest)
void ren_blit_image_turned(RenImage *image, RenRect sub, float cx, float cy, float w, float h, float deg, int flip, RenColor color); //< Replay: turned about its middle (cx, cy), w x h, deg clockwise; flip: mirrored left-right
int ren_draw_text(RenFont *font, const char *text, int x, int y, RenColor color);

// ----------------------------------------------------------------------------
// lite/rencache.h

void rencache_show_debug(bool enable);
void rencache_free_font(RenFont *font);
void rencache_free_image(RenImage *image); //< Replay
void rencache_draw_image(RenImage *image, unsigned serial, RenRect sub, RenRect dst, RenColor color); //< Replay (sub: a part; width 0: all)
void rencache_draw_image_turned(RenImage *image, unsigned serial, RenRect sub, RenRect dst, RenColor color, float deg, int flip); //< Replay: dst turned deg about its middle, flip: mirrored
void rencache_set_clip_rect(RenRect rect);
void rencache_draw_rect(RenRect rect, RenColor color);
void rencache_clear_rect(RenRect rect); //< Replay
void rencache_draw_line(float x1, float y1, float x2, float y2, float width, RenColor color); //< Replay: lines
void rencache_draw_polyline(const float *pts, int n, float width, RenColor color, RenColor color2); //< Replay
int  rencache_draw_text(RenFont *font, const char *text, int x, int y, RenColor color);
void rencache_invalidate(void);
void rencache_begin_frame(void);
void rencache_end_frame(void);

// ----------------------------------------------------------------------------
// lite/renderer.c

#define MAX_GLYPHSET 256

struct RenImage {
    RenColor *pixels;
    int width, height;
};

typedef struct {
    RenImage *image;
    stbtt_bakedchar glyphs[256];
} GlyphSet;

struct RenFont {
    void *data;
    stbtt_fontinfo stbfont;
    GlyphSet *sets[MAX_GLYPHSET];
    float size;
    int height;
};

static struct { int left, top, right, bottom; } lt_clip;

static const char* codepoint_to_utf8(unsigned c) { //< @r-lyeh
    static char s[4+1];
    lt_memset(s, 0, 5);
    /**/ if (c <     0x80) s[0] = c, s[1] = 0;
    else if (c <    0x800) s[0] = 0xC0 | ((c >>  6) & 0x1F), s[1] = 0x80 | ( c        & 0x3F), s[2] = 0;
    else if (c <  0x10000) s[0] = 0xE0 | ((c >> 12) & 0x0F), s[1] = 0x80 | ((c >>  6) & 0x3F), s[2] = 0x80 | ( c        & 0x3F), s[3] = 0;
    else if (c < 0x110000) s[0] = 0xF0 | ((c >> 18) & 0x07), s[1] = 0x80 | ((c >> 12) & 0x3F), s[2] = 0x80 | ((c >>  6) & 0x3F), s[3] = 0x80 | (c & 0x3F), s[4] = 0;
    return s;
}
static const char* utf8_to_codepoint(const char *p, unsigned *dst) {
    unsigned res, n;
    switch (*p & 0xf0) {
        case 0xf0 :  res = *p & 0x07;  n = 3;  break;
        case 0xe0 :  res = *p & 0x0f;  n = 2;  break;
        case 0xd0 :
        case 0xc0 :  res = *p & 0x1f;  n = 1;  break;
        default   :  res = *p;         n = 0;  break;
    }
    while (n-- && *p++) {               //< https://github.com/rxi/lite/issues/262
        res = (res << 6) | (*p & 0x3f); //< https://github.com/rxi/lite/issues/262
    }
    *dst = res;
    return p + 1;
}

void ren_init(void *win) {
    lt_surface *surf = lt_getsurface(lt_window());
    ren_set_clip_rect( (RenRect) { 0, 0, surf->w, surf->h } );
}


void ren_update_rects(RenRect *rects, int count) {
    lt_updatesurfacerects(lt_getsurface(lt_window()), (lt_rect*) rects, count);
}


void ren_set_clip_rect(RenRect rect) {
    lt_clip.left   = rect.x;
    lt_clip.top    = rect.y;
    lt_clip.right  = rect.x + rect.width;
    lt_clip.bottom = rect.y + rect.height;
}


void ren_get_size(int *x, int *y) {
    lt_surface *surf = lt_getsurface(lt_window());
    *x = surf->w;
    *y = surf->h;
}


RenImage* ren_new_image(int width, int height) {
    lt_assert(width > 0 && height > 0);
    RenImage *image = lt_malloc(sizeof(RenImage) + width * height * sizeof(RenColor));
    image->pixels = (void*) (image + 1);
    image->width = width;
    image->height = height;
    return image;
}


void ren_free_image(RenImage *image) {
    lt_free(image);
}


static GlyphSet* load_glyphset(RenFont *font, int idx) {
    GlyphSet *set = lt_calloc(1, sizeof(GlyphSet));

    /* init image */
    int width = 128;
    int height = 128;
retry:
    set->image = ren_new_image(width, height);

    /* load glyphs */
    float s =
        stbtt_ScaleForMappingEmToPixels(&font->stbfont, 1) /
        stbtt_ScaleForPixelHeight(&font->stbfont, 1);
    int res = stbtt_BakeFontBitmap(
        font->data, 0, font->size * s, (void*) set->image->pixels,
        width, height, idx * 256, 256, set->glyphs);

    /* retry with a larger image buffer if the buffer wasn't large enough */
    if (res < 0) {
        width *= 2;
        height *= 2;
        ren_free_image(set->image);
        goto retry;
    }

    /* adjust glyph yoffsets and xadvance */
    int ascent, descent, linegap;
    stbtt_GetFontVMetrics(&font->stbfont, &ascent, &descent, &linegap);
    float scale = stbtt_ScaleForMappingEmToPixels(&font->stbfont, font->size);
    int scaled_ascent = ascent * scale + 0.5;
    for (int i = 0; i < 256; i++) {
        set->glyphs[i].yoff += scaled_ascent;
        set->glyphs[i].xadvance = floor(set->glyphs[i].xadvance);
    }

    /* convert 8bit data to 32bit */
    for (int i = width * height - 1; i >= 0; i--) {
        uint8_t n = *((uint8_t*) set->image->pixels + i);
        set->image->pixels[i] = (RenColor) { .r = 255, .g = 255, .b = 255, .a = n };
    }

    return set;
}


static GlyphSet* get_glyphset(RenFont *font, int codepoint) {
    int idx = (codepoint >> 8) % MAX_GLYPHSET;
    if (!font->sets[idx]) {
        font->sets[idx] = load_glyphset(font, idx);
    }
    return font->sets[idx];
}


RenFont* ren_load_font(const char *filename, float size) {
    /* load font into buffer */ //< @r-lyeh: load font file before allocating `font`
    char *fontdata = lt_load_file(filename, NULL);
    if( !fontdata ) return NULL;

    RenFont *font = NULL;

    /* init font */
    font = lt_calloc(1, sizeof(RenFont));
    font->size = size;
    font->data = fontdata;

    /* init stbfont */
    int ok = stbtt_InitFont(&font->stbfont, font->data, 0);
    if (!ok) {
        if (font) { lt_free(font->data); }
        lt_free(font);
        return NULL;
    }

    /* get height and scale */
    int ascent, descent, linegap;
    stbtt_GetFontVMetrics(&font->stbfont, &ascent, &descent, &linegap);
    float scale = stbtt_ScaleForMappingEmToPixels(&font->stbfont, size);
    font->height = (ascent - descent + linegap) * scale + 0.5;

    /* make tab and newline glyphs invisible */
    stbtt_bakedchar *g = get_glyphset(font, '\n')->glyphs;
    g['\t'].x1 = g['\t'].x0;
    g['\n'].x1 = g['\n'].x0;

    return font;
}


void ren_free_font(RenFont *font) {
    for (int i = 0; i < MAX_GLYPHSET; i++) {
        GlyphSet *set = font->sets[i];
        if (set) {
            ren_free_image(set->image);
            lt_free(set);
        }
    }
    lt_free(font->data);
    lt_free(font);
}


void ren_set_font_tab_width(RenFont *font, int n) {
    GlyphSet *set = get_glyphset(font, '\t');
    set->glyphs['\t'].xadvance = n;
}


int ren_get_font_tab_width(RenFont *font) {
    GlyphSet *set = get_glyphset(font, '\t');
    return set->glyphs['\t'].xadvance;
}


int ren_get_font_width(RenFont *font, const char *text) {
    int x = 0;
    const char *p = text;
    unsigned codepoint;
    while (*p) {
        p = utf8_to_codepoint(p, &codepoint);
        GlyphSet *set = get_glyphset(font, codepoint);
        stbtt_bakedchar *g = &set->glyphs[codepoint & 0xff];
        x += g->xadvance;
    }
    return x;
}


int ren_get_font_height(RenFont *font) {
    return font->height;
}


static inline RenColor blend_pixel(RenColor dst, RenColor src) {
    int ia = 0xff - src.a;
    dst.r = ((src.r * src.a) + (dst.r * ia)) >> 8;
    dst.g = ((src.g * src.a) + (dst.g * ia)) >> 8;
    dst.b = ((src.b * src.a) + (dst.b * ia)) >> 8;
    dst.a = src.a + (dst.a * ia + 127) / 255;      //< Replay: alpha too (premultiplied: see rencache_end_frame)
    return dst;
}


static inline RenColor blend_pixel2(RenColor dst, RenColor src, RenColor color) {
    src.a = (src.a * color.a) >> 8;
    int ia = 0xff - src.a;
    dst.r = ((src.r * color.r * src.a) >> 16) + ((dst.r * ia) >> 8);
    dst.g = ((src.g * color.g * src.a) >> 16) + ((dst.g * ia) >> 8);
    dst.b = ((src.b * color.b * src.a) >> 16) + ((dst.b * ia) >> 8);
    dst.a = src.a + (dst.a * ia + 127) / 255;      //< Replay
    return dst;
}


#define rect_draw_loop(expr)        \
    for (int j = y1; j < y2; j++) {   \
        for (int i = x1; i < x2; i++) { \
            *d = expr;                    \
            d++;                          \
        }                               \
        d += dr;                        \
    }

void ren_clear_rect(RenRect rect) { //< Replay: its pixels transparent (premultiplied: all four 0), within the clip
    int x1 = rect.x < lt_clip.left ? lt_clip.left : rect.x;
    int y1 = rect.y < lt_clip.top  ? lt_clip.top  : rect.y;
    int x2 = rect.x + rect.width, y2 = rect.y + rect.height;
    x2 = x2 > lt_clip.right  ? lt_clip.right  : x2;
    y2 = y2 > lt_clip.bottom ? lt_clip.bottom : y2;
    if (x1 >= x2 || y1 >= y2) { return; }
    lt_surface *surf = lt_getsurface(lt_window());
    for (int y = y1; y < y2; y++) { memset((RenColor*) surf->pixels + (size_t) y * surf->w + x1, 0, sizeof(RenColor) * (size_t) (x2 - x1)); }
}
void ren_draw_rect(RenRect rect, RenColor color) {
    if (color.a == 0) { return; }

    int x1 = rect.x < lt_clip.left ? lt_clip.left : rect.x;
    int y1 = rect.y < lt_clip.top  ? lt_clip.top  : rect.y;
    int x2 = rect.x + rect.width;
    int y2 = rect.y + rect.height;
    x2 = x2 > lt_clip.right  ? lt_clip.right  : x2;
    y2 = y2 > lt_clip.bottom ? lt_clip.bottom : y2;

    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *d = (RenColor*) surf->pixels;
    d += x1 + y1 * surf->w;
    int dr = surf->w - (x2 - x1);

    if (color.a == 0xff) {
        rect_draw_loop(color);
    } else {
        rect_draw_loop(blend_pixel(*d, color));
    }
}


//< Replay: anti-aliased line of `width` px (round caps), clipped like rects.
// Per row, only the span the line can touch is visited; each pixel gets its
// coverage from its distance to the segment.
void ren_draw_line(float x1, float y1, float x2, float y2, float width, RenColor color) {
    if (color.a == 0) { return; }
    float hw = width * 0.5f, dx = x2 - x1, dy = y2 - y1, len2 = dx * dx + dy * dy;
    int bx1 = (int) floorf(fminf(x1, x2) - hw - 1), by1 = (int) floorf(fminf(y1, y2) - hw - 1);
    int bx2 = (int) ceilf(fmaxf(x1, x2) + hw + 1),  by2 = (int) ceilf(fmaxf(y1, y2) + hw + 1);
    if (bx1 < lt_clip.left) { bx1 = lt_clip.left; }
    if (by1 < lt_clip.top) { by1 = lt_clip.top; }
    if (bx2 > lt_clip.right) { bx2 = lt_clip.right; }
    if (by2 > lt_clip.bottom) { by2 = lt_clip.bottom; }
    if (bx1 >= bx2 || by1 >= by2) { return; }
    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *pixels = (RenColor*) surf->pixels;
    for (int y = by1; y < by2; y++) {
        float cy = y + 0.5f;
        int sx = bx1, ex = bx2;
        if (fabsf(dy) > 0.01f) {                    // the line's x at this row, +- its reach
            float xc = x1 + (cy - y1) * dx / dy;
            float half = (hw + 1.5f) * sqrtf(len2) / fabsf(dy);
            int a = (int) floorf(xc - half), b = (int) ceilf(xc + half);
            if (a > sx) { sx = a; }
            if (b < ex) { ex = b; }
        }
        RenColor *d = pixels + y * surf->w;
        for (int x = sx; x < ex; x++) {
            float cx = x + 0.5f;
            float t = len2 > 0 ? ((cx - x1) * dx + (cy - y1) * dy) / len2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float px = x1 + t * dx - cx, py = y1 + t * dy - cy;
            float cov = hw + 0.5f - sqrtf(px * px + py * py);
            if (cov <= 0) { continue; }
            RenColor c = color;
            if (cov < 1) { c.a = (uint8_t) (color.a * cov); }
            d[x] = blend_pixel(d[x], c);
        }
    }
}


//< Replay: a polyline (n points, x y pairs) as ONE stroke: each pixel blended
// once, its coverage the most any segment gives it. Joined lines drawn one by
// one blend their round ends twice: beads along a translucent curve.
// color2: its colour at the far end (blended along its length, per pixel: a
// gradient costs nothing more here, a software renderer: no batches to split).
void ren_draw_polyline(const float *pts, int n, float width, RenColor color) { ren_draw_polyline2(pts, n, width, color, color); }
void ren_draw_polyline2(const float *pts, int n, float width, RenColor color, RenColor color2) {
    if ((color.a == 0 && color2.a == 0) || n < 2) { return; }
    int grad = memcmp(&color, &color2, sizeof color) != 0;
    if (n == 2 && !grad) { ren_draw_line(pts[0], pts[1], pts[2], pts[3], width, color); return; }
    static float *cum = NULL;                      // (the length along it to each point: where a pixel is, 0..1)
    static int cum_n = 0;
    float total = 0;
    if (grad) {
        if (n > cum_n) { float *c = (float*) realloc(cum, sizeof(float) * n); if (!c) { return; } cum = c; cum_n = n; }
        cum[0] = 0;
        for (int i = 1; i < n; i++) {
            float dx = pts[i * 2] - pts[i * 2 - 2], dy = pts[i * 2 + 1] - pts[i * 2 - 1];
            total += sqrtf(dx * dx + dy * dy);
            cum[i] = total;
        }
        if (total <= 0) { total = 1; }
    }
    float hw = width * 0.5f;
    float minx = pts[0], maxx = pts[0], miny = pts[1], maxy = pts[1];
    for (int i = 1; i < n; i++) {
        minx = fminf(minx, pts[i * 2]); maxx = fmaxf(maxx, pts[i * 2]);
        miny = fminf(miny, pts[i * 2 + 1]); maxy = fmaxf(maxy, pts[i * 2 + 1]);
    }
    int bx1 = (int) floorf(minx - hw - 1), by1 = (int) floorf(miny - hw - 1);
    int bx2 = (int) ceilf(maxx + hw + 1),  by2 = (int) ceilf(maxy + hw + 1);
    if (bx1 < lt_clip.left) { bx1 = lt_clip.left; }
    if (by1 < lt_clip.top) { by1 = lt_clip.top; }
    if (bx2 > lt_clip.right) { bx2 = lt_clip.right; }
    if (by2 > lt_clip.bottom) { by2 = lt_clip.bottom; }
    if (bx1 >= bx2 || by1 >= by2) { return; }
    static float *row = NULL, *rowt = NULL;        // (a row's coverage, the stroke's width at most; where along it, 0..1)
    static int row_n = 0;
    int W = bx2 - bx1;
    if (W > row_n) {
        float *r = (float*) realloc(row, sizeof(float) * W);
        if (!r) { return; }
        row = r;
        float *rt = (float*) realloc(rowt, sizeof(float) * W);
        if (!rt) { return; }
        rowt = rt;
        for (int i = row_n; i < W; i++) { row[i] = 0; rowt[i] = 0; }
        row_n = W;
    }
    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *pixels = (RenColor*) surf->pixels;
    for (int y = by1; y < by2; y++) {
        float cy = y + 0.5f;
        int lo = bx2, hi = bx1;
        for (int i = 0; i + 1 < n; i++) {
            float x1 = pts[i * 2], y1 = pts[i * 2 + 1], x2 = pts[i * 2 + 2], y2 = pts[i * 2 + 3];
            if (cy < fminf(y1, y2) - hw - 1.5f || cy > fmaxf(y1, y2) + hw + 1.5f) { continue; }
            float dx = x2 - x1, dy = y2 - y1, len2 = dx * dx + dy * dy;
            int sx = (int) floorf(fminf(x1, x2) - hw - 1), ex = (int) ceilf(fmaxf(x1, x2) + hw + 1);
            if (fabsf(dy) > 0.01f) {
                float xc = x1 + (cy - y1) * dx / dy;
                float half = (hw + 1.5f) * sqrtf(len2) / fabsf(dy);
                int a = (int) floorf(xc - half), b = (int) ceilf(xc + half);
                if (a > sx) { sx = a; }
                if (b < ex) { ex = b; }
            }
            if (sx < bx1) { sx = bx1; }
            if (ex > bx2) { ex = bx2; }
            for (int x = sx; x < ex; x++) {
                float cx = x + 0.5f;
                float t = len2 > 0 ? ((cx - x1) * dx + (cy - y1) * dy) / len2 : 0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                float px = x1 + t * dx - cx, py = y1 + t * dy - cy;
                float cov = hw + 0.5f - sqrtf(px * px + py * py);
                if (cov <= 0) { continue; }
                if (cov > 1) { cov = 1; }
                float *r = &row[x - bx1];
                if (cov > *r) { *r = cov; if (grad) { rowt[x - bx1] = (cum[i] + t * (cum[i + 1] - cum[i])) / total; } }
            }
            if (sx < lo) { lo = sx; }
            if (ex > hi) { hi = ex; }
        }
        RenColor *d = pixels + y * surf->w;
        for (int x = lo; x < hi; x++) {
            float *r = &row[x - bx1];
            if (*r > 0) {
                RenColor c = color;
                if (grad) {
                    float u = rowt[x - bx1], v = 1 - u;
                    c.r = (uint8_t) (color.r * v + color2.r * u + 0.5f); c.g = (uint8_t) (color.g * v + color2.g * u + 0.5f);
                    c.b = (uint8_t) (color.b * v + color2.b * u + 0.5f); c.a = (uint8_t) (color.a * v + color2.a * u + 0.5f);
                }
                if (*r < 1) { c.a = (uint8_t) (c.a * *r); }
                d[x] = blend_pixel(d[x], c);
                *r = 0;
            }
        }
    }
}


void ren_draw_image(RenImage *image, RenRect *sub, int x, int y, RenColor color) {
    if (color.a == 0) { return; }

    /* clip */
    int n;
    if ((n = lt_clip.left - x) > 0) { sub->width  -= n; sub->x += n; x += n; }
    if ((n = lt_clip.top  - y) > 0) { sub->height -= n; sub->y += n; y += n; }
    if ((n = x + sub->width  - lt_clip.right ) > 0) { sub->width  -= n; }
    if ((n = y + sub->height - lt_clip.bottom) > 0) { sub->height -= n; }

    if (sub->width <= 0 || sub->height <= 0) {
        return;
    }

    /* draw */
    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *s = image->pixels;
    RenColor *d = (RenColor*) surf->pixels;
    s += sub->x + sub->y * image->width;
    d += x + y * surf->w;
    int sr = image->width - sub->width;
    int dr = surf->w - sub->width;

    for (int j = 0; j < sub->height; j++) {
        for (int i = 0; i < sub->width; i++) {
            *d = blend_pixel2(*d, *s, color);
            d++;
            s++;
        }
        d += dr;
        s += sr;
    }
}


//< Replay: an image (or the part sub of it: a tile of a sheet), scaled into
// dst (nearest pixel), alpha-blended, tinted by color; only the clipped part
// of dst is visited (a huge zoom costs what the screen does)
void ren_blit_image(RenImage *image, RenRect sub, RenRect dst, RenColor color) {
    if (!image || dst.width <= 0 || dst.height <= 0 || color.a == 0) { return; }
    if (sub.width <= 0 || sub.height <= 0) { sub = (RenRect) { 0, 0, image->width, image->height }; }
    if (sub.x < 0 || sub.y < 0 || sub.x + sub.width > image->width || sub.y + sub.height > image->height) { return; }
    int x1 = maxi(dst.x, lt_clip.left), y1 = maxi(dst.y, lt_clip.top);
    int x2 = mini(dst.x + dst.width, lt_clip.right), y2 = mini(dst.y + dst.height, lt_clip.bottom);
    if (x1 >= x2 || y1 >= y2) { return; }
    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *pixels = (RenColor*) surf->pixels;
    bool plain = color.r == 255 && color.g == 255 && color.b == 255 && color.a == 255;
    for (int j = y1; j < y2; j++) {
        int sy = sub.y + (int) (((long long) (j - dst.y) * sub.height) / dst.height);
        const RenColor *srow = image->pixels + (size_t) sy * image->width + sub.x;
        RenColor *d = pixels + (size_t) j * surf->w + x1;
        for (int i = x1; i < x2; i++, d++) {
            RenColor s = srow[((long long) (i - dst.x) * sub.width) / dst.width];
            if (plain) {
                if (s.a == 255) { *d = s; } else if (s.a) { *d = blend_pixel(*d, s); }
            } else {
                *d = blend_pixel2(*d, s, color);
            }
        }
    }
}

void ren_blit_image_turned(RenImage *image, RenRect sub, float cx, float cy, float w, float h, float deg, int flip, RenColor color) { //< Replay
    if (!image || w <= 0 || h <= 0 || color.a == 0) { return; }
    if (sub.width <= 0 || sub.height <= 0) { sub = (RenRect) { 0, 0, image->width, image->height }; }
    if (sub.x < 0 || sub.y < 0 || sub.x + sub.width > image->width || sub.y + sub.height > image->height) { return; }
    float a = deg * 3.14159265f / 180.f, c = cosf(a), sn = sinf(a);
    float ex = (fabsf(c) * w + fabsf(sn) * h) / 2, ey = (fabsf(sn) * w + fabsf(c) * h) / 2;   /* its box, turned */
    int x1 = maxi((int) floorf(cx - ex), lt_clip.left), y1 = maxi((int) floorf(cy - ey), lt_clip.top);
    int x2 = mini((int) ceilf(cx + ex), lt_clip.right), y2 = mini((int) ceilf(cy + ey), lt_clip.bottom);
    if (x1 >= x2 || y1 >= y2) { return; }
    lt_surface *surf = lt_getsurface(lt_window());
    RenColor *pixels = (RenColor*) surf->pixels;
    bool plain = color.r == 255 && color.g == 255 && color.b == 255 && color.a == 255;
    for (int j = y1; j < y2; j++) {
        RenColor *d = pixels + (size_t) j * surf->w + x1;
        for (int i = x1; i < x2; i++, d++) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            float u = dx * c + dy * sn, v = -dx * sn + dy * c;   /* back into its own frame */
            if (u < -w / 2 || u >= w / 2 || v < -h / 2 || v >= h / 2) { continue; }
            int sx = (int) ((u + w / 2) / w * sub.width), sy = (int) ((v + h / 2) / h * sub.height);
            if (sx >= sub.width) { sx = sub.width - 1; }
            if (sy >= sub.height) { sy = sub.height - 1; }
            if (flip) { sx = sub.width - 1 - sx; }
            RenColor s = image->pixels[(size_t) (sub.y + sy) * image->width + sub.x + sx];
            if (plain) {
                if (s.a == 255) { *d = s; } else if (s.a) { *d = blend_pixel(*d, s); }
            } else {
                *d = blend_pixel2(*d, s, color);
            }
        }
    }
}

int ren_draw_text(RenFont *font, const char *text, int x, int y, RenColor color) {
    RenRect rect;
    const char *p = text;
    unsigned codepoint;
    while (*p) {
        p = utf8_to_codepoint(p, &codepoint);
        GlyphSet *set = get_glyphset(font, codepoint);
        stbtt_bakedchar *g = &set->glyphs[codepoint & 0xff];
        rect.x = g->x0;
        rect.y = g->y0;
        rect.width = g->x1 - g->x0;
        rect.height = g->y1 - g->y0;
        ren_draw_image(set->image, &rect, x + g->xoff, y + g->yoff, color);
        x += g->xadvance;
    }
    return x;
}

// ----------------------------------------------------------------------------
// lite/renderer_font.c

static int f_load(lua_State *L) {
    const char *filename  = luaL_checkstring(L, 1);
    float size = luaL_checknumber(L, 2);
    RenFont **self = lua_newuserdata(L, sizeof(*self));
    luaL_setmetatable(L, API_TYPE_FONT);
    *self = ren_load_font(filename, size);
    if (!*self) { luaL_error(L, "failed to load font"); }
    return 1;
}


static int f_set_tab_width(lua_State *L) {
    RenFont **self = luaL_checkudata(L, 1, API_TYPE_FONT);
    int n = luaL_checknumber(L, 2);
    ren_set_font_tab_width(*self, n);
    return 0;
}


static int f_GC(lua_State *L) {
    RenFont **self = luaL_checkudata(L, 1, API_TYPE_FONT);
    if (*self) { rencache_free_font(*self); }
    return 0;
}


static int f_get_width(lua_State *L) {
    RenFont **self = luaL_checkudata(L, 1, API_TYPE_FONT);
    const char *text = luaL_checkstring(L, 2);
    lua_pushnumber(L, ren_get_font_width(*self, text) );
    return 1;
}


static int f_get_height(lua_State *L) {
    RenFont **self = luaL_checkudata(L, 1, API_TYPE_FONT);
    lua_pushnumber(L, ren_get_font_height(*self) );
    return 1;
}


int luaopen_renderer_font(lua_State *L) {
    static const luaL_Reg lib[] = {
        { "__gc",          f_GC            },
        { "load",          f_load          },
        { "set_tab_width", f_set_tab_width },
        { "get_width",     f_get_width     },
        { "get_height",    f_get_height    },
        { NULL, NULL }
    };
    luaL_newmetatable(L, API_TYPE_FONT);
    luaL_setfuncs(L, lib, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    return 1;
}

// ----------------------------------------------------------------------------
// lite/renderer_api.c

static RenColor checkcolor(lua_State *L, int idx, int def) {
    RenColor color;
    if (lua_isnoneornil(L, idx)) {
        return (RenColor) { def, def, def, 255 };
    }
    lua_rawgeti(L, idx, 1);
    lua_rawgeti(L, idx, 2);
    lua_rawgeti(L, idx, 3);
    lua_rawgeti(L, idx, 4);
    color.r = luaL_checknumber(L, -4);
    color.g = luaL_checknumber(L, -3);
    color.b = luaL_checknumber(L, -2);
    color.a = luaL_optnumber(L, -1, 255);
    lua_pop(L, 4);
    return color;
}


static int f_show_debug(lua_State *L) {
    luaL_checkany(L, 1);
    rencache_show_debug(lua_toboolean(L, 1));
    return 0;
}


static int f_get_size(lua_State *L) {
    int w, h;
    ren_get_size(&w, &h);
    lua_pushnumber(L, w);
    lua_pushnumber(L, h);
    return 2;
}


static int f_begin_frame(lua_State *L) {
    rencache_begin_frame();
    return 0;
}


unsigned long long lite_raster_ns, lite_raster_n;    //< Replay: --profile (rasterizing + uploading lite's changed cells)
unsigned long long lite_upload_ns, lite_upload_rects; //< Replay: --profile (of which uploading: time, rects)
static int f_end_frame(lua_State *L) {
    Uint64 t0 = SDL_GetTicksNS();
    rencache_end_frame();
    lite_raster_ns += SDL_GetTicksNS() - t0; lite_raster_n++;
    return 0;
}


static int f_set_clip_rect(lua_State *L) {
    RenRect rect;
    rect.x = luaL_checknumber(L, 1);
    rect.y = luaL_checknumber(L, 2);
    rect.width = luaL_checknumber(L, 3);
    rect.height = luaL_checknumber(L, 4);
    rencache_set_clip_rect(rect);
    return 0;
}


//< Replay: renderer.clear_rect(x, y, w, h): a hole in lite's picture (transparent), for what the host
// draws under it there (a 3D view: plugins/modelview); what lite draws over it later covers it
static int f_clear_rect(lua_State *L) {
    RenRect rect;
    rect.x = luaL_checknumber(L, 1); rect.y = luaL_checknumber(L, 2);
    rect.width = luaL_checknumber(L, 3); rect.height = luaL_checknumber(L, 4);
    rencache_clear_rect(rect);
    return 0;
}
static int f_draw_rect(lua_State *L) {
    RenRect rect;
    rect.x = luaL_checknumber(L, 1);
    rect.y = luaL_checknumber(L, 2);
    rect.width = luaL_checknumber(L, 3);
    rect.height = luaL_checknumber(L, 4);
    RenColor color = checkcolor(L, 5, 255);
    rencache_draw_rect(rect, color);
    return 0;
}


//< Replay: renderer.draw_line(x1, y1, x2, y2, width, color)
static int f_draw_line(lua_State *L) {
    float x1 = luaL_checknumber(L, 1), y1 = luaL_checknumber(L, 2);
    float x2 = luaL_checknumber(L, 3), y2 = luaL_checknumber(L, 4);
    float w = luaL_optnumber(L, 5, 1);
    RenColor color = checkcolor(L, 6, 255);
    rencache_draw_line(x1, y1, x2, y2, w, color);
    return 0;
}


//< Replay: renderer.draw_polyline({ x1, y1, x2, y2, ... }, width, color [, color2]): one stroke
// (color2: its colour at the end, blended along it)
static int f_draw_polyline(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    int m = (int) lua_rawlen(L, 1) / 2;
    if (m > 512) { m = 512; }
    float pts[1024];
    for (int i = 0; i < m * 2; i++) { lua_rawgeti(L, 1, i + 1); pts[i] = (float) lua_tonumber(L, -1); lua_pop(L, 1); }
    float w = luaL_optnumber(L, 2, 1);
    RenColor color = checkcolor(L, 3, 255);
    RenColor color2 = lua_istable(L, 4) ? checkcolor(L, 4, 255) : color;
    rencache_draw_polyline(pts, m, w, color, color2);
    return 0;
}


static int f_draw_text(lua_State *L) {
    RenFont **font = luaL_checkudata(L, 1, API_TYPE_FONT);
    const char *text = luaL_checkstring(L, 2);
    int x = luaL_checknumber(L, 3);
    int y = luaL_checknumber(L, 4);
    RenColor color = checkcolor(L, 5, 255);
    x = rencache_draw_text(*font, text, x, y, color);
    lua_pushnumber(L, x);
    return 1;
}

//< Replay: images. renderer.image.load(path) -> Image | nil, err (PNG, JPG,
// BMP, TGA, GIF's first frame: stb_image); img:get_size() -> w, h;
// renderer.draw_image(img, x, y, w, h [, color [, sx, sy, sw, sh]]): the
// whole image (or its part sx, sy, sw, sh: a tile of a sheet) scaled into
// that rect. A draw command like the others: the redraw cache knows
// when it changed (each loaded image has its own serial)
typedef struct { RenImage *img; unsigned serial; } LtImage;
static unsigned lt_image_serial;
//< Replay: the host's decoder / encoder when it has one (editor/images.h: QOI, WebP, PUG too)
#ifndef LT_IMAGE_DECODE
static unsigned char *lt_stb_decode(const void *d, int s, int *w, int *h) { int n = 0; return stbi_load_from_memory((const unsigned char *) d, s, w, h, &n, 4); }
#define LT_IMAGE_DECODE(d, s, w, h) lt_stb_decode(d, s, w, h)
#endif

static int f_image_load(lua_State *L) {
    const char *filename = luaL_checkstring(L, 1);
    int size = 0;
    unsigned char *data = (unsigned char*) lt_load_file(filename, &size);
    if (!data) { lua_pushnil(L); lua_pushfstring(L, "can't read %s", filename); return 2; }
    int w = 0, h = 0, n = 0;
    unsigned char *rgba = LT_IMAGE_DECODE(data, size, &w, &h);
    free(data);
    if (!rgba) { lua_pushnil(L); lua_pushfstring(L, "%s: %s", filename, stbi_failure_reason()); return 2; }
    RenImage *img = ren_new_image(w, h);
    for (int i = 0; i < w * h; i++) {
        img->pixels[i] = (RenColor) { .r = rgba[i * 4], .g = rgba[i * 4 + 1], .b = rgba[i * 4 + 2], .a = rgba[i * 4 + 3] };
    }
    free(rgba);
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: renderer.image.decode(bytes [, "base64"]) -> Image | nil, err: an image from a string (a thumbnail of
// a .thumbnails.lua: base64 text)
static int f_image_decode(lua_State *L) {
    size_t n = 0;
    const char *s = luaL_checklstring(L, 1, &n);
    const char *enc = luaL_optstring(L, 2, "");
    unsigned char *raw = NULL;
    const unsigned char *data = (const unsigned char *) s;
    int size = (int) n;
    if (strcmp(enc, "base64") == 0) {
        raw = (unsigned char *) malloc(n / 4 * 3 + 3);
        if (!raw) { lua_pushnil(L); lua_pushstring(L, "no memory"); return 2; }
        int o = 0; unsigned v = 0, bits = 0;
        for (size_t i = 0; i < n; i++) {
            int c = s[i], d;
            if (c >= 'A' && c <= 'Z') d = c - 'A'; else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
            else if (c >= '0' && c <= '9') d = c - '0' + 52; else if (c == '+') d = 62; else if (c == '/') d = 63;
            else continue;                          /* ('=', line breaks) */
            v = v << 6 | (unsigned) d; bits += 6;
            if (bits >= 8) { bits -= 8; raw[o++] = (unsigned char) (v >> bits & 255); }
        }
        data = raw; size = o;
    }
    int w = 0, h = 0;
    unsigned char *rgba = size > 0 ? LT_IMAGE_DECODE(data, size, &w, &h) : NULL;
    free(raw);
    if (!rgba) { lua_pushnil(L); lua_pushstring(L, "can't decode the image"); return 2; }
    RenImage *img = ren_new_image(w, h);
    for (int i = 0; i < w * h; i++) {
        img->pixels[i] = (RenColor) { .r = rgba[i * 4], .g = rgba[i * 4 + 1], .b = rgba[i * 4 + 2], .a = rgba[i * 4 + 3] };
    }
    free(rgba);
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

static int f_image_gc(lua_State *L) {
    LtImage *self = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    if (self->img) { rencache_free_image(self->img); self->img = NULL; }
    return 0;
}

static int f_image_get_size(lua_State *L) {
    LtImage *self = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    lua_pushnumber(L, self->img ? self->img->width : 0);
    lua_pushnumber(L, self->img ? self->img->height : 0);
    return 2;
}

//< Replay: img:encode([kind [, quality]]) -> base64 text | nil, err: the image's pixels as a file of that kind
// ("pug": JPG colour + PNG alpha, the default; "png", "jpg", "qoi"), base64 (the content browser's cached
// previews: <folder>/.thumbnails.lua). renderer.image.decode(text, "base64") reads it back
static int f_image_encode(lua_State *L) {
    LtImage *self = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    const char *kind = luaL_optstring(L, 2, "pug");
    int q = (int) luaL_optinteger(L, 3, 80);
    if (!self->img || self->img->width <= 0) { lua_pushnil(L); lua_pushstring(L, "no image"); return 2; }
#ifdef LT_IMAGE_ENCODE
    int w = self->img->width, h = self->img->height;
    unsigned char *rgba = (unsigned char *) malloc((size_t) w * h * 4);
    if (!rgba) { lua_pushnil(L); lua_pushstring(L, "no memory"); return 2; }
    for (int i = 0; i < w * h; i++) {
        RenColor c = self->img->pixels[i];
        rgba[i * 4] = c.r; rgba[i * 4 + 1] = c.g; rgba[i * 4 + 2] = c.b; rgba[i * 4 + 3] = c.a;
    }
    size_t n = 0;
    unsigned char *enc = LT_IMAGE_ENCODE(kind, w, h, rgba, q, &n);
    free(rgba);
    if (!enc) { lua_pushnil(L); lua_pushstring(L, "can't encode"); return 2; }
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned) enc[i] << 16 | (i + 1 < n ? (unsigned) enc[i + 1] << 8 : 0) | (i + 2 < n ? enc[i + 2] : 0);
        char o[4] = { B64[v >> 18 & 63], B64[v >> 12 & 63], i + 1 < n ? B64[v >> 6 & 63] : '=', i + 2 < n ? B64[v & 63] : '=' };
        luaL_addlstring(&b, o, 4);
    }
    free(enc);
    luaL_pushresult(&b);
    return 1;
#else
    (void) kind; (void) q;
    lua_pushnil(L); lua_pushstring(L, "no encoder"); return 2;
#endif
}

//< Replay: renderer.image.write_atlas(path, w, h, { { file =, x =, y = [, deg = 90] }... })
// -> true | nil, err: each image file (PNG, JPG...) copied at x, y into a w x h
// RGBA picture (clear elsewhere; cut at its edges), written as a PNG
// (plugins/atlaspacker: the packed sheet). deg = 90: turned a quarter clockwise
// (an image w x h takes h x w there). renderer.image.compose(w, h, entries)
// -> Image | nil, err: the same picture, to draw (the packer's preview)
static void lt_write_io(void *ctx, void *data, int size) { SDL_WriteIO((SDL_IOStream*) ctx, data, (size_t) size); }
static unsigned char *lt_compose(lua_State *L, int W, int H, int t, char *err, size_t errsize) {
    if (W <= 0 || H <= 0 || W > 16384 || H > 16384) { SDL_strlcpy(err, "bad size", errsize); return NULL; }
    unsigned char *out = calloc((size_t) W * H, 4);
    if (!out) { SDL_strlcpy(err, "out of memory", errsize); return NULL; }
    int n = (int) lua_rawlen(L, t);
    for (int k = 1; k <= n; k++) {
        lua_rawgeti(L, t, k);
        lua_getfield(L, -1, "file"); const char *file = lua_tostring(L, -1);
        lua_getfield(L, -2, "x"); int x = (int) lua_tointeger(L, -1);
        lua_getfield(L, -3, "y"); int y = (int) lua_tointeger(L, -1);
        lua_getfield(L, -4, "deg"); int rot = ((int) lua_tointeger(L, -1) % 360 + 360) % 360 == 90;
        int size = 0, w = 0, h = 0, c = 0;
        unsigned char *data = file ? (unsigned char*) lt_load_file(file, &size) : NULL;
        unsigned char *rgba = data ? LT_IMAGE_DECODE(data, size, &w, &h) : NULL;
        free(data);
        if (!rgba) {
            free(out);
            SDL_snprintf(err, errsize, "can't read %s", file ? file : "?");
            lua_pop(L, 5);
            return NULL;
        }
        for (int j = 0; j < h; j++) {
            for (int i = 0; i < w; i++) {
                int ox = rot ? x + (h - 1 - j) : x + i, oy = rot ? y + i : y + j;   // (turned: its left column on top)
                if (ox < 0 || ox >= W || oy < 0 || oy >= H) { continue; }
                memcpy(out + ((size_t) oy * W + ox) * 4, rgba + ((size_t) j * w + i) * 4, 4);
            }
        }
        free(rgba);
        lua_pop(L, 5);
    }
    return out;
}
static int f_image_write_atlas(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    int W = (int) luaL_checkinteger(L, 2), H = (int) luaL_checkinteger(L, 3);
    luaL_checktype(L, 4, LUA_TTABLE);
    char err[1100];
    unsigned char *out = lt_compose(L, W, H, 4, err, sizeof err);
    if (!out) { lua_pushnil(L); lua_pushstring(L, err); return 2; }
    SDL_IOStream *io = SDL_IOFromFile(path, "wb");
#ifdef LT_IMAGE_ENCODE                             //< Replay: its format by its extension (.png .jpg .qoi .pug)
    size_t en = 0;
    const char *dot = strrchr(path, '.');
    unsigned char *enc = LT_IMAGE_ENCODE(dot ? dot + 1 : "png", W, H, out, 0, &en);
    int ok = io && enc && SDL_WriteIO(io, enc, en) == en;
    free(enc);
#else
    int ok = io && stbi_write_png_to_func(lt_write_io, io, W, H, 4, out, W * 4);
#endif
    if (io) { SDL_CloseIO(io); }
    free(out);
    if (!ok) { lua_pushnil(L); lua_pushfstring(L, "can't write %s", path); return 2; }
    lua_pushboolean(L, 1);
    return 1;
}
//< Replay: renderer.image.convert(from, to [, quality]) -> true | nil, err: a picture
// read (any format the host reads) and written in the format of `to`'s extension
// (.png .jpg .qoi .pug; quality 1..100 for .jpg / .pug's colour, 85 if not given)
static int f_image_convert(lua_State *L) {
    const char *from = luaL_checkstring(L, 1), *to = luaL_checkstring(L, 2);
    int q = (int) luaL_optinteger(L, 3, 0);
    int size = 0, w = 0, h = 0;
    unsigned char *data = (unsigned char*) lt_load_file(from, &size);
    unsigned char *rgba = data ? LT_IMAGE_DECODE(data, size, &w, &h) : NULL;
    free(data);
    if (!rgba) { lua_pushnil(L); lua_pushfstring(L, "can't read %s", from); return 2; }
#ifdef LT_IMAGE_ENCODE
    size_t en = 0;
    const char *dot = strrchr(to, '.');
    unsigned char *enc = LT_IMAGE_ENCODE(dot ? dot + 1 : "png", w, h, rgba, q, &en);
#else
    unsigned char *enc = NULL; size_t en = 0; (void) q;
#endif
    free(rgba);
    SDL_IOStream *io = enc ? SDL_IOFromFile(to, "wb") : NULL;
    int ok = io && SDL_WriteIO(io, enc, en) == en;
    if (io) { SDL_CloseIO(io); }
    free(enc);
    if (!ok) { lua_pushnil(L); lua_pushfstring(L, "can't write %s", to); return 2; }
    lua_pushboolean(L, 1);
    return 1;
}
//< Replay: renderer.image.write_rgba(path, w, h, pixels [, quality]) -> true | nil, err:
// raw RGBA bytes (a string, w * h * 4) written in the format of path's extension
// (plugins/spriteanim: an Aseprite file's frames, as a sheet)
static int f_image_write_rgba(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    int W = (int) luaL_checkinteger(L, 2), H = (int) luaL_checkinteger(L, 3);
    size_t n = 0;
    const char *px = luaL_checklstring(L, 4, &n);
    int q = (int) luaL_optinteger(L, 5, 0);
    if (W <= 0 || H <= 0 || n < (size_t) W * H * 4) { lua_pushnil(L); lua_pushstring(L, "bad size"); return 2; }
#ifdef LT_IMAGE_ENCODE
    size_t en = 0;
    const char *dot = strrchr(path, '.');
    unsigned char *enc = LT_IMAGE_ENCODE(dot ? dot + 1 : "png", W, H, (const unsigned char *) px, q, &en);
#else
    unsigned char *enc = NULL; size_t en = 0; (void) q;
#endif
    SDL_IOStream *io = enc ? SDL_IOFromFile(path, "wb") : NULL;
    int ok = io && SDL_WriteIO(io, enc, en) == en;
    if (io) { SDL_CloseIO(io); }
    free(enc);
    if (!ok) { lua_pushnil(L); lua_pushfstring(L, "can't write %s", path); return 2; }
    lua_pushboolean(L, 1);
    return 1;
}
static int f_image_compose(lua_State *L) {
    int W = (int) luaL_checkinteger(L, 1), H = (int) luaL_checkinteger(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    char err[1100];
    unsigned char *rgba = lt_compose(L, W, H, 3, err, sizeof err);
    if (!rgba) { lua_pushnil(L); lua_pushstring(L, err); return 2; }
    RenImage *img = ren_new_image(W, H);
    for (int i = 0; i < W * H; i++) {
        img->pixels[i] = (RenColor) { .r = rgba[i * 4], .g = rgba[i * 4 + 1], .b = rgba[i * 4 + 2], .a = rgba[i * 4 + 3] };
    }
    free(rgba);
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: img:resized(w, h) -> a new image, w x h: each pixel the mean of the ones it covers (a
// thumbnail kept small: the content browser's pictures)
static int f_image_resized(lua_State *L) {
    LtImage *src = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    int w = (int) luaL_checkinteger(L, 2), h = (int) luaL_checkinteger(L, 3);
    if (!src->img || w <= 0 || h <= 0 || w > 4096 || h > 4096) { lua_pushnil(L); return 1; }
    int W = src->img->width, H = src->img->height;
    RenImage *img = ren_new_image(w, h);
    for (int y = 0; y < h; y++) {
        int y0 = y * H / h, y1 = SDL_max(y0 + 1, (y + 1) * H / h);
        for (int x = 0; x < w; x++) {
            int x0 = x * W / w, x1 = SDL_max(x0 + 1, (x + 1) * W / w);
            unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int yy = y0; yy < y1 && yy < H; yy++) for (int xx = x0; xx < x1 && xx < W; xx++) {
                RenColor c = src->img->pixels[yy * W + xx];
                r += c.r * c.a; g += c.g * c.a; b += c.b * c.a; a += c.a; n++;   // (weighted by alpha: no dark fringes)
            }
            RenColor o = { 0 };
            if (a) { o.r = (uint8_t)(r / a); o.g = (uint8_t)(g / a); o.b = (uint8_t)(b / a); }
            o.a = (uint8_t)(n ? a / n : 0);
            img->pixels[y * w + x] = o;
        }
    }
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: renderer.image.from_rgba(w, h, pixels) -> Image | nil: a picture from RGBA bytes (a string,
// w * h * 4: the host's, e.g. host_model_thumb's model thumbnails in the tree)
static int f_image_from_rgba(lua_State *L) {
    int w = (int) luaL_checkinteger(L, 1), h = (int) luaL_checkinteger(L, 2);
    size_t n = 0;
    const unsigned char *px = (const unsigned char *) luaL_checklstring(L, 3, &n);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || n < (size_t) w * h * 4) { lua_pushnil(L); return 1; }
    RenImage *img = ren_new_image(w, h);
    for (int i = 0; i < w * h; i++) img->pixels[i] = (RenColor) { .r = px[i * 4], .g = px[i * 4 + 1], .b = px[i * 4 + 2], .a = px[i * 4 + 3] };
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: img:silhouette() -> a new image: its shape in white, its alpha kept
// (drawn with a colour: that colour; the sprite animator's outlines)
static int f_image_silhouette(lua_State *L) {
    LtImage *src = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    if (!src->img) { lua_pushnil(L); return 1; }
    int W = src->img->width, H = src->img->height;
    RenImage *img = ren_new_image(W, H);
    for (int i = 0; i < W * H; i++) { img->pixels[i] = (RenColor) { .r = 255, .g = 255, .b = 255, .a = src->img->pixels[i].a }; }
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: img:outline(x, y, w, h, r [, cut]) -> a new image (w + 2r) x (h + 2r):
// white where a pixel of that part isn't solid (alpha under `cut`, default
// 128) but one within r of it is (8 ways): its outline, r px thick, opaque
// (drawn with a colour: that colour). The part's own pixels only (not its
// neighbours' in a sheet). The sprite animator's outlines.
static int f_image_outline(lua_State *L) {
    LtImage *src = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    int x0 = (int) luaL_checkinteger(L, 2), y0 = (int) luaL_checkinteger(L, 3);
    int w = (int) luaL_checkinteger(L, 4), h = (int) luaL_checkinteger(L, 5);
    int r = (int) luaL_optinteger(L, 6, 1), cut = (int) luaL_optinteger(L, 7, 128);
    if (!src->img || w <= 0 || h <= 0 || w > 8192 || h > 8192 || r < 0 || r > 16) { lua_pushnil(L); return 1; }
    int W = w + 2 * r, H = h + 2 * r, iw = src->img->width, ih = src->img->height;
    #define SOLID(px, py) ((px) >= 0 && (py) >= 0 && (px) < w && (py) < h && x0 + (px) >= 0 && y0 + (py) >= 0 && x0 + (px) < iw && y0 + (py) < ih \
                           && src->img->pixels[(size_t) (y0 + (py)) * iw + x0 + (px)].a >= cut)
    RenImage *img = ren_new_image(W, H);
    for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) {
        int px = i - r, py = j - r;
        bool on = false;
        if (!SOLID(px, py)) {
            for (int dy = -r; dy <= r && !on; dy++) for (int dx = -r; dx <= r && !on; dx++) if (SOLID(px + dx, py + dy)) on = true;
        }
        img->pixels[(size_t) j * W + i] = (RenColor) { .r = 255, .g = 255, .b = 255, .a = on ? 255 : 0 };
    }
    #undef SOLID
    LtImage *self = lua_newuserdata(L, sizeof(*self));
    self->img = img;
    self->serial = ++lt_image_serial;
    luaL_setmetatable(L, API_TYPE_IMAGE);
    return 1;
}

//< Replay: renderer.image.regions(path [, alpha]) -> { { x, y, w, h }... } | nil, err:
// the boxes around each patch of pixels that show (alpha above `alpha`, 0..255,
// default 16; touching corners count: 8-connected), specks under 4 px left
// out (plugins/atlaspacker: a Game & Watch screen's segments, from its "on" picture)
static int f_image_regions(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    int cut = (int) luaL_optinteger(L, 2, 16);
    int size = 0, w = 0, h = 0, c = 0;
    unsigned char *data = (unsigned char*) lt_load_file(path, &size);
    unsigned char *rgba = data ? LT_IMAGE_DECODE(data, size, &w, &h) : NULL;
    free(data);
    if (!rgba) { lua_pushnil(L); lua_pushfstring(L, "can't read %s", path); return 2; }
    unsigned char *seen = calloc((size_t) w * h, 1);
    int *stack = malloc(sizeof(int) * (size_t) w * h);
    if (!seen || !stack) { free(seen); free(stack); free(rgba); lua_pushnil(L); lua_pushstring(L, "out of memory"); return 2; }
    lua_newtable(L);
    int n = 0;
    for (int p0 = 0; p0 < w * h; p0++) {
        if (seen[p0] || rgba[p0 * 4 + 3] <= cut) { continue; }
        int top = 0, x0 = w, y0 = h, x1 = -1, y1 = -1, count = 0;
        stack[top++] = p0; seen[p0] = 1;
        while (top > 0) {
            int p = stack[--top], x = p % w, y = p / w;
            count++;
            if (x < x0) { x0 = x; } if (x > x1) { x1 = x; } if (y < y0) { y0 = y; } if (y > y1) { y1 = y; }
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) { continue; }
                    int q = ny * w + nx;
                    if (!seen[q] && rgba[q * 4 + 3] > cut) { seen[q] = 1; stack[top++] = q; }
                }
            }
        }
        if (count < 4) { continue; }
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, x0); lua_setfield(L, -2, "x");
        lua_pushinteger(L, y0); lua_setfield(L, -2, "y");
        lua_pushinteger(L, x1 - x0 + 1); lua_setfield(L, -2, "w");
        lua_pushinteger(L, y1 - y0 + 1); lua_setfield(L, -2, "h");
        lua_rawseti(L, -2, ++n);
    }
    free(seen); free(stack); free(rgba);
    return 1;
}

static int f_draw_image(lua_State *L) {
    LtImage *self = luaL_checkudata(L, 1, API_TYPE_IMAGE);
    RenRect dst;
    dst.x = luaL_checknumber(L, 2);
    dst.y = luaL_checknumber(L, 3);
    dst.width = luaL_checknumber(L, 4);
    dst.height = luaL_checknumber(L, 5);
    RenColor color = lua_isnoneornil(L, 6) ? (RenColor) { 255, 255, 255, 255 } : checkcolor(L, 6, 255);
    RenRect sub = { 0, 0, 0, 0 };
    if (!lua_isnoneornil(L, 7)) {
        sub.x = luaL_checknumber(L, 7); sub.y = luaL_checknumber(L, 8);
        sub.width = luaL_checknumber(L, 9); sub.height = luaL_checknumber(L, 10);
    }
    float deg = (float) luaL_optnumber(L, 11, 0); //< Replay: turned (degrees, clockwise), mirrored
    int flip = lua_toboolean(L, 12);
    if (self->img) { rencache_draw_image_turned(self->img, self->serial, sub, dst, color, deg, flip); }
    return 0;
}

static int luaopen_renderer_image(lua_State *L) {
    static const luaL_Reg lib[] = {
        { "__gc",     f_image_gc       },
        { "load",     f_image_load     },
        { "decode",   f_image_decode   },
        { "encode",   f_image_encode   },
        { "write_atlas", f_image_write_atlas },
        { "convert",  f_image_convert  },
        { "write_rgba", f_image_write_rgba },
        { "from_rgba", f_image_from_rgba },
        { "resized",  f_image_resized  },
        { "compose",  f_image_compose  },
        { "silhouette", f_image_silhouette },
        { "outline",  f_image_outline  },
        { "regions",  f_image_regions  },
        { "get_size", f_image_get_size },
        { NULL,       NULL             }
    };
    luaL_newmetatable(L, API_TYPE_IMAGE);
    luaL_setfuncs(L, lib, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    return 1;
}

int luaopen_renderer(lua_State *L) {
    static const luaL_Reg lib[] = {
        { "draw_image",    f_draw_image    }, //< Replay
        { "show_debug",    f_show_debug    },
        { "get_size",      f_get_size      },
        { "begin_frame",   f_begin_frame   },
        { "end_frame",     f_end_frame     },
        { "set_clip_rect", f_set_clip_rect },
        { "draw_rect",     f_draw_rect     },
        { "clear_rect",    f_clear_rect    }, //< Replay
        { "draw_line",     f_draw_line     }, //< Replay
        { "draw_polyline", f_draw_polyline }, //< Replay
        { "draw_text",     f_draw_text     },
        { NULL,            NULL            }
    };
    luaL_newlib(L, lib);
    luaopen_renderer_font(L);
    lua_setfield(L, -2, "font");
    luaopen_renderer_image(L); //< Replay
    lua_setfield(L, -2, "image");
    return 1;
}

// ----------------------------------------------------------------------------
// lite/rencache.c

/* a cache over the software renderer -- all drawing operations are stored as
** commands when issued. At the end of the frame we write the commands to a grid
** of hash values, take the cells that have changed since the previous frame,
** merge them into dirty rectangles and redraw only those regions */

#define CELLS_X 80
#define CELLS_Y 50
#define CELL_SIZE 96
#define COMMAND_BUF_SIZE (1024 * 1024 * 8) //< Replay: was 512 KB (the node graph draws many lines)

enum { FREE_FONT, SET_CLIP, DRAW_TEXT, DRAW_RECT, DRAW_LINE, DRAW_IMAGE, FREE_IMAGE, DRAW_POLY, CLEAR_RECT }; //< Replay: DRAW_LINE, images, DRAW_POLY, CLEAR_RECT

typedef struct {
    int type, size;
    RenRect rect;
    RenColor color;
    RenFont *font;
    int tab_width;
    char text[0];
} Command;


static unsigned cells_buf1[CELLS_X * CELLS_Y];
static unsigned cells_buf2[CELLS_X * CELLS_Y];
static unsigned *cells_prev = cells_buf1;
static unsigned *cells = cells_buf2;
static RenRect rect_buf[CELLS_X * CELLS_Y / 2];
static char command_buf[COMMAND_BUF_SIZE];
static int command_buf_idx;
static bool command_buf_lost; //< Replay: a frame's commands didn't fit: the next one redraws everything
static RenRect screen_rect;
static bool show_debug;


/* 32bit fnv-1a hash */
#define HASH_INITIAL 2166136261

static void hash(unsigned *h, const void *data, int size) {
    const unsigned char *p = data;
    while (size--) {
        *h = (*h ^ *p++) * 16777619;
    }
}


static inline int cell_idx(int x, int y) {
    return x + y * CELLS_X;
}


static inline bool rects_overlap(RenRect a, RenRect b) {
    return b.x + b.width  >= a.x && b.x <= a.x + a.width
            && b.y + b.height >= a.y && b.y <= a.y + a.height;
}


static RenRect intersect_rects(RenRect a, RenRect b) {
    int x1 = maxi(a.x, b.x);
    int y1 = maxi(a.y, b.y);
    int x2 = mini(a.x + a.width, b.x + b.width);
    int y2 = mini(a.y + a.height, b.y + b.height);
    return (RenRect) { x1, y1, max(0, x2 - x1), max(0, y2 - y1) };
}


static RenRect merge_rects(RenRect a, RenRect b) {
    int x1 = mini(a.x, b.x);
    int y1 = mini(a.y, b.y);
    int x2 = maxi(a.x + a.width, b.x + b.width);
    int y2 = maxi(a.y + a.height, b.y + b.height);
    return (RenRect) { x1, y1, x2 - x1, y2 - y1 };
}


static Command* push_command(int type, int size) {
    size_t alignment = 7; // alignof(max_align_t) - 1; //< C11 https://github.com/rxi/lite/pull/292/commits/ad1bdf56e3f212446e1c61fd45de8b94de5e2bc3
    size = (size + alignment) & ~alignment; //< https://github.com/rxi/lite/pull/292/commits/ad1bdf56e3f212446e1c61fd45de8b94de5e2bc3
    int n = command_buf_idx + size;
    if (n > COMMAND_BUF_SIZE) {
        if (!command_buf_lost) fprintf(stderr, "Warning: (" __FILE__ "): exhausted command buffer\n");
        command_buf_lost = true; //< Replay: what's dropped would leave stale cells: the next frame redraws all
        return NULL;
    }
    Command *cmd = (Command*) (command_buf + command_buf_idx);
    command_buf_idx = n;
    lt_memset(cmd, 0, sizeof(Command));
    cmd->type = type;
    cmd->size = size;
    return cmd;
}


static bool next_command(Command **prev) {
    if (*prev == NULL) {
        *prev = (Command*) command_buf;
    } else {
        *prev = (Command*) (((char*) *prev) + (*prev)->size);
    }
    return *prev != ((Command*) (command_buf + command_buf_idx));
}


void rencache_show_debug(bool enable) {
    show_debug = enable;
}


void rencache_free_font(RenFont *font) {
    Command *cmd = push_command(FREE_FONT, sizeof(Command));
    if (cmd) { cmd->font = font; }
}


void rencache_set_clip_rect(RenRect rect) {
    Command *cmd = push_command(SET_CLIP, sizeof(Command));
    if (cmd) { cmd->rect = intersect_rects(rect, screen_rect); }
}


void rencache_clear_rect(RenRect rect) { //< Replay: a hole (alpha 0): what the host draws under lite shows there
    if (!rects_overlap(screen_rect, rect)) { return; }
    Command *cmd = push_command(CLEAR_RECT, sizeof(Command));
    if (cmd) { cmd->rect = rect; cmd->color = (RenColor) { 0, 0, 0, 0 }; }
}
void rencache_draw_rect(RenRect rect, RenColor color) {
    if (!rects_overlap(screen_rect, rect)) { return; }
    Command *cmd = push_command(DRAW_RECT, sizeof(Command));
    if (cmd) {
        cmd->rect = rect;
        cmd->color = color;
    }
}


//< Replay: a polyline command: rect its bounding box, tab_width its points (the x y pairs follow)
void rencache_draw_polyline(const float *pts, int n, float width, RenColor color, RenColor color2) {
    if (n < 2) { return; }
    float hw = width * 0.5f + 1;
    float minx = pts[0], maxx = pts[0], miny = pts[1], maxy = pts[1];
    for (int i = 1; i < n; i++) {
        minx = fminf(minx, pts[i * 2]); maxx = fmaxf(maxx, pts[i * 2]);
        miny = fminf(miny, pts[i * 2 + 1]); maxy = fmaxf(maxy, pts[i * 2 + 1]);
    }
    RenRect rect;
    rect.x = (int) floorf(minx - hw);
    rect.y = (int) floorf(miny - hw);
    rect.width = (int) ceilf(maxx + hw) - rect.x;
    rect.height = (int) ceilf(maxy + hw) - rect.y;
    if (!rects_overlap(screen_rect, rect)) { return; }
    Command *cmd = push_command(DRAW_POLY, sizeof(Command) + (n * 2 + 2) * sizeof(float));   // (width, color2, the points)
    if (cmd) {
        memcpy(cmd->text, &width, sizeof(float));
        memcpy(cmd->text + sizeof(float), &color2, sizeof(RenColor));
        memcpy(cmd->text + 2 * sizeof(float), pts, n * 2 * sizeof(float));
        cmd->tab_width = n;
        cmd->rect = rect;
        cmd->color = color;
    }
}


//< Replay: a line command; rect = its bounding box (for the dirty cells),
// the end points and width follow the command (they are part of its hash)
void rencache_draw_line(float x1, float y1, float x2, float y2, float width, RenColor color) {
    float hw = width * 0.5f + 1;
    RenRect rect;
    rect.x = (int) floorf(fminf(x1, x2) - hw);
    rect.y = (int) floorf(fminf(y1, y2) - hw);
    rect.width = (int) ceilf(fmaxf(x1, x2) + hw) - rect.x;
    rect.height = (int) ceilf(fmaxf(y1, y2) + hw) - rect.y;
    if (!rects_overlap(screen_rect, rect)) { return; }
    Command *cmd = push_command(DRAW_LINE, sizeof(Command) + 5 * sizeof(float));
    if (cmd) {
        float v[5] = { x1, y1, x2, y2, width };
        memcpy(cmd->text, v, sizeof v);
        cmd->rect = rect;
        cmd->color = color;
    }
}


int rencache_draw_text(RenFont *font, const char *text, int x, int y, RenColor color) {
    RenRect rect;
    rect.x = x;
    rect.y = y;
    rect.width = ren_get_font_width(font, text);
    rect.height = ren_get_font_height(font);

    if (rects_overlap(screen_rect, rect)) {
        int sz = strlen(text) + 1;
        Command *cmd = push_command(DRAW_TEXT, sizeof(Command) + sz);
        if (cmd) {
            memcpy(cmd->text, text, sz);
            cmd->color = color;
            cmd->font = font;
            cmd->rect = rect;
            cmd->tab_width = ren_get_font_tab_width(font);
        }
    }

    return x + rect.width;
}


void rencache_invalidate(void) {
    lt_memset(cells_prev, 0xff, sizeof(cells_buf1));
}


//< Replay: an image's command: the image and its serial follow it (part of
// its hash: another image, or the same one reloaded, redraws)
typedef struct { RenImage *img; unsigned serial; RenRect sub; float deg, cx, cy, w, h; int flip, turned; } ImageArgs;

void rencache_draw_image(RenImage *image, unsigned serial, RenRect sub, RenRect dst, RenColor color) {
    if (!rects_overlap(screen_rect, dst)) { return; }
    Command *cmd = push_command(DRAW_IMAGE, sizeof(Command) + sizeof(ImageArgs));
    if (cmd) {
        ImageArgs a = { image, serial, sub, 0, 0, 0, 0, 0, 0, 0 };
        memcpy(cmd->text, &a, sizeof a);
        cmd->rect = dst;
        cmd->color = color;
    }
}
void rencache_draw_image_turned(RenImage *image, unsigned serial, RenRect sub, RenRect dst, RenColor color, float deg, int flip) { //< Replay
    if (deg == 0 && !flip) { rencache_draw_image(image, serial, sub, dst, color); return; }
    float cx = dst.x + dst.width / 2.f, cy = dst.y + dst.height / 2.f;
    float a = deg * 3.14159265f / 180.f, c = fabsf(cosf(a)), sn = fabsf(sinf(a));
    float ex = (c * dst.width + sn * dst.height) / 2, ey = (sn * dst.width + c * dst.height) / 2;
    RenRect box = { (int) floorf(cx - ex), (int) floorf(cy - ey), (int) ceilf(2 * ex) + 2, (int) ceilf(2 * ey) + 2 };   /* (the region it dirties) */
    if (!rects_overlap(screen_rect, box)) { return; }
    Command *cmd = push_command(DRAW_IMAGE, sizeof(Command) + sizeof(ImageArgs));
    if (cmd) {
        ImageArgs ia = { image, serial, sub, deg, cx, cy, (float) dst.width, (float) dst.height, flip ? 1 : 0, 1 };
        memcpy(cmd->text, &ia, sizeof ia);
        cmd->rect = box;
        cmd->color = color;
    }
}


void rencache_free_image(RenImage *image) { //< Replay: freed after the frame that may still draw it
    Command *cmd = push_command(FREE_IMAGE, sizeof(Command) + sizeof(ImageArgs));
    if (cmd) { ImageArgs a = { image, 0, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0, 0 }; memcpy(cmd->text, &a, sizeof a); }
    else { ren_free_image(image); }
}


void rencache_begin_frame(void) {
    /* reset all cells if the screen width/height has changed */
    int w, h;
    ren_get_size(&w, &h);
    if (screen_rect.width != w || h != screen_rect.height) {
        screen_rect.width = w;
        screen_rect.height = h;
        rencache_invalidate();
    }
}


static void update_overlapping_cells(RenRect r, unsigned h) {
    int x1 = r.x / CELL_SIZE;
    int y1 = r.y / CELL_SIZE;
    int x2 = (r.x + r.width) / CELL_SIZE;
    int y2 = (r.y + r.height) / CELL_SIZE;

    for (int y = y1; y <= y2; y++) {
        for (int x = x1; x <= x2; x++) {
            int idx = cell_idx(x, y);
            hash(&cells[idx], &h, sizeof(h));
        }
    }
}


static void push_rect(RenRect r, int *count) {
    /* try to merge with existing rectangle */
    for (int i = *count - 1; i >= 0; i--) {
        RenRect *rp = &rect_buf[i];
        if (rects_overlap(*rp, r)) {
            *rp = merge_rects(*rp, r);
            return;
        }
    }
    /* couldn't merge with previous rectangle: push */
    rect_buf[(*count)++] = r;
}


void rencache_end_frame(void) {
    /* update cells from commands */
    Command *cmd = NULL;
    RenRect cr = screen_rect;
    while (next_command(&cmd)) {
        if (cmd->type == SET_CLIP) { cr = cmd->rect; }
        RenRect r = intersect_rects(cmd->rect, cr);
        if (r.width == 0 || r.height == 0) { continue; }
        unsigned h = HASH_INITIAL;
        hash(&h, cmd, cmd->size);
        update_overlapping_cells(r, h);
    }

    /* push rects for all cells changed from last frame, reset cells */
    int rect_count = 0;
    int max_x = screen_rect.width / CELL_SIZE + 1;
    int max_y = screen_rect.height / CELL_SIZE + 1;
    for (int y = 0; y < max_y; y++) {
        for (int x = 0; x < max_x; x++) {
            /* compare previous and current cell for change */
            int idx = cell_idx(x, y);
            if (cells[idx] != cells_prev[idx]) {
                push_rect((RenRect) { x, y, 1, 1 }, &rect_count);
            }
            cells_prev[idx] = HASH_INITIAL;
        }
    }

    /* expand rects from cells to pixels */
    for (int i = 0; i < rect_count; i++) {
        RenRect *r = &rect_buf[i];
        r->x *= CELL_SIZE;
        r->y *= CELL_SIZE;
        r->width *= CELL_SIZE;
        r->height *= CELL_SIZE;
        *r = intersect_rects(*r, screen_rect);
    }

    /* redraw updated regions */
    bool has_free_commands = false;
    for (int i = 0; i < rect_count; i++) {
        /* draw */
        RenRect r = rect_buf[i];
        ren_set_clip_rect(r);
        { //< Replay: from transparent: the surface is premultiplied ARGB, composed over the game
            lt_surface *surf = lt_getsurface(lt_window());
            RenColor *row = (RenColor*) surf->pixels + r.x + r.y * surf->w;
            for (int j = 0; j < r.height; j++, row += surf->w) { lt_memset(row, 0, r.width * sizeof(RenColor)); }
        }

        cmd = NULL;
        while (next_command(&cmd)) {
            switch (cmd->type) {
                case FREE_FONT:
                    has_free_commands = true;
                    break;
                case SET_CLIP:
                    ren_set_clip_rect(intersect_rects(cmd->rect, r));
                    break;
                case DRAW_RECT:
                    ren_draw_rect(cmd->rect, cmd->color);
                    break;
                case CLEAR_RECT: //< Replay
                    ren_clear_rect(cmd->rect);
                    break;
                case DRAW_POLY: { //< Replay
                    float w;
                    RenColor c2;
                    memcpy(&w, cmd->text, sizeof w);
                    memcpy(&c2, cmd->text + sizeof(float), sizeof c2);
                    ren_draw_polyline2((const float*) (cmd->text + 2 * sizeof(float)), cmd->tab_width, w, cmd->color, c2);
                    break;
                }
                case DRAW_LINE: { //< Replay
                    float v[5];
                    memcpy(v, cmd->text, sizeof v);
                    ren_draw_line(v[0], v[1], v[2], v[3], v[4], cmd->color);
                    break;
                }
                case DRAW_IMAGE: { //< Replay
                    ImageArgs a;
                    memcpy(&a, cmd->text, sizeof a);
                    if (a.turned) { ren_blit_image_turned(a.img, a.sub, a.cx, a.cy, a.w, a.h, a.deg, a.flip, cmd->color); }
                    else { ren_blit_image(a.img, a.sub, cmd->rect, cmd->color); }
                    break;
                }
                case FREE_IMAGE:
                    has_free_commands = true;
                    break;
                case DRAW_TEXT:
                    ren_set_font_tab_width(cmd->font, cmd->tab_width);
                    ren_draw_text(cmd->font, cmd->text, cmd->rect.x, cmd->rect.y, cmd->color);
                    break;
            }
        }

        if (show_debug) {
            RenColor color = { rand(), rand(), rand(), 50 };
            ren_draw_rect(r, color);
        }
    }

    /* update dirty rects */
    if (rect_count > 0) {
        extern unsigned long long lite_upload_ns, lite_upload_rects;   //< Replay: --profile
        Uint64 t0 = SDL_GetTicksNS();
        ren_update_rects(rect_buf, rect_count);
        lite_upload_ns += SDL_GetTicksNS() - t0; lite_upload_rects += rect_count;
    }

    /* free fonts (and images) */
    (void) has_free_commands; //< Replay: always looked for (a frame that redrew nothing still frees what was let go)
    {
        cmd = NULL;
        while (next_command(&cmd)) {
            if (cmd->type == FREE_FONT) {
                ren_free_font(cmd->font);
            }
            if (cmd->type == FREE_IMAGE) { //< Replay
                ImageArgs a;
                memcpy(&a, cmd->text, sizeof a);
                ren_free_image(a.img);
            }
        }
    }

    /* swap cell buffer and reset */
    unsigned *tmp = cells;
    cells = cells_prev;
    cells_prev = tmp;
    command_buf_idx = 0;
    if (command_buf_lost) { rencache_invalidate(); command_buf_lost = false; } //< Replay: (what was dropped: drawn next frame)
}

// ----------------------------------------------------------------------------
// lite/system.c

static int f_set_cursor(lua_State *L) {
    static const char *cursor_opts[] = {
        "arrow",
        "ibeam",
        "sizeh",
        "sizev",
        "hand",
        "crosshair",                               /* Replay: the node graph's wires (drag across to tie them) */
        "sizenwse", "sizenesw", "move",            /* Replay: a corner dragged (two ways), something dragged anywhere (the sprite animator) */
        NULL
    };
    int n = luaL_checkoption(L, 1, "arrow", cursor_opts);
    lt_setcursor(n);
    return 0;
}

static int f_set_window_title(lua_State *L) {
    const char *title = luaL_checkstring(L, 1);
    lt_setwindowtitle(title);
    return 0;
}
static int f_set_window_mode(lua_State *L) {
    static const char *window_opts[] = { "normal", "maximized", "fullscreen", 0 };
    enum { WIN_NORMAL, WIN_MAXIMIZED, WIN_FULLSCREEN };
    int n = luaL_checkoption(L, 1, "normal", window_opts);
    lt_setwindowmode(n);
    return 0;
}
static int f_window_has_focus(lua_State *L) {
    unsigned flags = lt_haswindowfocus();
    lua_pushboolean(L, flags);
    return 1;
}

// system.show_dialog(title, msg, button1, ...) -> the button picked, 1..n (0: closed)  (Replay)
static int f_show_dialog(lua_State *L) {
    const char *title = luaL_checkstring(L, 1);
    const char *msg = luaL_checkstring(L, 2);
    const char *labels[4];
    int n = lua_gettop(L) - 2;
    if (n > 4) n = 4;
    for (int i = 0; i < n; i++) labels[i] = luaL_checkstring(L, 3 + i);
    lua_pushinteger(L, n > 0 ? lt_dialog(title, msg, labels, n) : 0);
    return 1;
}

static int f_show_confirm_dialog(lua_State *L) {
    const char *title = luaL_checkstring(L, 1);
    const char *msg = luaL_checkstring(L, 2);
    int id = lt_prompt(msg, title); // 0:no, 1:yes
    lua_pushboolean(L, !!id);
    return 1;
}

static int f_chdir(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    int err = chdir(path);
    if (err) { luaL_error(L, "chdir() failed"); }
    return 0;
}
static int f_list_dir(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    lua_newtable(L);
    lt_globpath(L, path);
    return 1;
}
static int f_absolute_path(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    char *res = lt_realpath(path, NULL);
    if (!res) { return 0; }
    lua_pushstring(L, res);
    lt_realpath_free(res);
    return 1;
}
//< Replay: system.mkdir(path) -> true | nil, err: a folder, its parents too (SDL_CreateDirectory)
static int f_mkdir(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  if (!SDL_CreateDirectory(path)) { lua_pushnil(L); lua_pushstring(L, SDL_GetError()); return 2; }
  lua_pushboolean(L, 1);
  return 1;
}

static int f_get_file_info(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);

    struct stat s;
    int err = stat(path, &s);
    if (err < 0) {
        lua_pushnil(L);
        lua_pushstring(L, strerror(errno));
        return 2;
    }

    lua_newtable(L);
    lua_pushnumber(L, s.st_mtime);
    lua_setfield(L, -2, "modified");

    lua_pushnumber(L, s.st_size);
    lua_setfield(L, -2, "size");

    if (S_ISREG(s.st_mode)) {
        lua_pushstring(L, "file");
    } else if (S_ISDIR(s.st_mode)) {
        lua_pushstring(L, "dir");
    } else {
        lua_pushnil(L);
    }
    lua_setfield(L, -2, "type");

    return 1;
}


static int f_get_clipboard(lua_State *L) {
    const char *text = lt_getclipboard(lt_window());
    if (!text) { return 0; }
    lua_pushstring(L, text);
    return 1;
}
static int f_set_clipboard(lua_State *L) {
    const char *text = luaL_checkstring(L, 1);
    lt_setclipboard(lt_window(), text);
    return 0;
}


static int f_get_display_size(lua_State *L) {   // the monitor's size in pixels: sizes that look the same everywhere
    int w = 0, h = 0;
    lt_displaysize(&w, &h);
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
}

static int f_get_time(lua_State *L) {
    double ss = lt_time_ms() / 1000.0;
    lua_pushnumber(L, ss);
    return 1;
}
static int f_sleep(lua_State *L) {
    double ss = luaL_checknumber(L, 1);
    lt_sleep_ms(ss * 1000);
    return 0;
}


static int f_exec(lua_State *L) {
    size_t len;
    const char *cmd = luaL_checklstring(L, 1, &len);
    char *buf = lt_malloc(len + 32);
    if (!buf) { luaL_error(L, "buffer allocation failed"); }
#if _WIN32
    sprintf(buf, "cmd /c \"%s\"", cmd);
    WinExec(buf, SW_HIDE);
#else
    sprintf(buf, "%s &", cmd);
    int res = system(buf);
#endif
    lt_free(buf);
    return 0;
}


static int f_fuzzy_match(lua_State *L) {
    const char *str = luaL_checkstring(L, 1);
    const char *ptn = luaL_checkstring(L, 2);
    int score = 0;
    int run = 0;

    while (*str && *ptn) {
        while (*str == ' ') { str++; }
        while (*ptn == ' ') { ptn++; }
        if (tolower(*str) == tolower(*ptn)) {
            score += run * 10 - (*str != *ptn);
            run++;
            ptn++;
        } else {
            score -= 10;
            run = 0;
        }
        str++;
    }
    if (*ptn) { return 0; }

    lua_pushnumber(L, score - (int) strlen(str));
    return 1;
}

static int f_poll_event(lua_State *L) { // init.lua > core.step() wakes on mousemoved || inputtext
    int rc = lt_poll_event(L);
    return rc;
}

int luaopen_system(lua_State *L) {
    static const luaL_Reg lib[] = {
        { "poll_event",          f_poll_event          },
        { "set_cursor",          f_set_cursor          },
        { "set_window_title",    f_set_window_title    },
        { "set_window_mode",     f_set_window_mode     },
        { "window_has_focus",    f_window_has_focus    },
        { "show_confirm_dialog", f_show_confirm_dialog },
        { "show_dialog",         f_show_dialog         },
        { "chdir",               f_chdir               },
        { "list_dir",            f_list_dir            },
        { "absolute_path",       f_absolute_path       },
        { "get_file_info",       f_get_file_info       },
        { "mkdir",               f_mkdir               },
        { "get_clipboard",       f_get_clipboard       },
        { "set_clipboard",       f_set_clipboard       },
        { "get_time",            f_get_time            },
        { "get_display_size",    f_get_display_size    },
        { "sleep",               f_sleep               },
        { "exec",                f_exec                },
        { "fuzzy_match",         f_fuzzy_match         },
        { NULL, NULL }
    };
    luaL_newlib(L, lib);
    return 1;
}

// ----------------------------------------------------------------------------
// lite/api/api.c

void api_load_libs(lua_State *L) {
    static const luaL_Reg libs[] = {
        { "system",    luaopen_system     },
        { "renderer",  luaopen_renderer   },
        { NULL, NULL }
    };
    for (int i = 0; libs[i].name; i++) {
        luaL_requiref(L, libs[i].name, libs[i].func, 1);
    }
}

// ----------------------------------------------------------------------------
// lite/main.c

void lt_init(lua_State *L, void *handle, const char *pathdata, int argc, char **argv, float scale, const char *platform, const char *pathexe) {
    // setup renderer
    ren_init(handle);

    // setup lua context
    api_load_libs(L);

    lua_newtable(L);
    for (int i = 0; i < argc; i++) {
        lua_pushstring(L, argv[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_setglobal(L, "ARGS");

    lua_pushstring(L, "1.11");
    lua_setglobal(L, "VERSION");

    lua_pushstring(L, platform);
    lua_setglobal(L, "PLATFORM");

    lua_pushnumber(L, scale);
    lua_setglobal(L, "SCALE");

    lua_pushstring(L, pathdata);
    lua_setglobal(L, "DATADIR");

    lua_pushstring(L, pathexe);
    lua_setglobal(L, "EXEFILE");

    // init lite
    luaL_dostring(L, "core = {}");
    luaL_dostring(L,
        "xpcall(function()\n"
        "  SCALE = tonumber(os.getenv(\"LITE_SCALE\")) or SCALE\n"
        "  PATHSEP = package.config:sub(1, 1)\n"
        "  EXEDIR = EXEFILE:match(\"^(.+)[/\\\\].*$\")\n"
        "  USERDIR = EXEDIR .. 'data/user/'\n"
        "  package.path = EXEDIR .. '/data/?.lua;' .. package.path\n"
        "  package.path = EXEDIR .. '/data/?/init.lua;' .. package.path\n"
        "  core = require('core')\n"
        "  core.init()\n"
        "end, function(err)\n"
        "  print('Error: ' .. tostring(err))\n"
        "  print(debug.traceback(nil, 2))\n"
        "  if core and core.on_error then\n"
        "    pcall(core.on_error, err)\n"
        "  end\n"
        "  os.exit(1)\n"
        "end)"
    );
}
void lt_tick(struct lua_State *L) {
    luaL_dostring(L,
        "xpcall(function()\n"
        "  core.run1()\n"
        "end, function(err)\n"
        "  print('Error: ' .. tostring(err))\n"
        "  print(debug.traceback(nil, 2))\n"
        "  if core and core.on_error then\n"
        "    pcall(core.on_error, err)\n"
        "  end\n"
        "  os.exit(1)\n"
        "end)"
    );
}
