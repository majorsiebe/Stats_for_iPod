/***************************************************************************
 * Spun 2.0: the new looks (Bold, Poster). Classic is the original drawing
 * in wrapped_core.h; a page without a new-look version stays Classic, and
 * so does any page whose fonts are missing.
 *
 * Only for the deck plugin (WRAPPED_WITH_LOOKS) on targets with room: the
 * Classic's 2 MB plugin buffer. The iPod Video keeps Classic.
 *
 * How a page animates: the still parts are drawn once and the screen is
 * copied to look_bg; every frame puts back only the rectangles that move
 * from that copy and redraws what's in them. Frames follow current_tick,
 * so a slow device drops frames instead of stretching the animation.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#ifndef SPUN_LOOK_H
#define SPUN_LOOK_H

#if defined(WRAPPED_WITH_LOOKS) && LCD_WIDTH == 320 && LCD_HEIGHT == 240 \
    && LCD_DEPTH == 16 && PLUGIN_BUFFER_SIZE >= 0x100000
#define SPUN_LOOKS 1
#endif

#ifdef SPUN_LOOKS

enum { LOOK_CLASSIC = 0, LOOK_BOLD, LOOK_POSTER, LOOK_N };

/* ---- fonts: Inter (SIL OFL 1.1), converted with tools/convttf ----
 * Each .fnt is read whole into Spun's own memory and Spun draws the glyphs
 * itself. Rockbox's font_load would take core memory instead, which the
 * core frees by stopping and restarting the audio buffer (music stutters
 * when Spun opens), and its font slots are shared with the theme, or
 * with WFP's shell, where the sixth Spun font already didn't fit. */
#define LOOK_DIR "/.rockbox/spun/"
enum { LF_HERO70, LF_HERO87, LF_HEAD29, LF_B20, LF_B13, LF_S15, LF_N };
static const char * const look_font_file[LF_N] = {
    "70-InterDisplay-Black-num.fnt", "87-InterDisplay-Black-num.fnt",
    "29-InterDisplay-Black.fnt", "20-Inter-Bold.fnt", "13-Inter-Bold.fnt",
    "15-Inter-SemiBold.fnt",
};

/* one loaded font (the RB12 layout of firmware/font.c, depth 1 = 4-bit) */
struct sfont {
    int maxwidth, height, ascent;
    unsigned first, size, defch;
    const unsigned char *bits, *width;
    const uint16_t *off16;
    const uint32_t *off32;
};
static struct sfont look_sf[LF_N];
static int look_font[LF_N];      /* the font's own index once loaded, else -1 */
static unsigned look_tried;      /* bit per font: loading already attempted */
#define LOOK_FONTMEM (212 * 1024)            /* all six are ~200 KB */
static unsigned char look_fontmem[LOOK_FONTMEM] __attribute__((aligned(4)));
static size_t look_fontmem_used;

static uint32_t sf_u32(const unsigned char *b)
{
    return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}

static unsigned sf_u16(const unsigned char *b)
{
    return b[0] | b[1] << 8;
}

static bool sf_load(int lf)
{
    char path[64];
    rb->snprintf(path, sizeof path, LOOK_DIR "%s", look_font_file[lf]);
    int fd = rb->open(path, O_RDONLY);
    if (fd < 0)
        return false;
    long sz = rb->filesize(fd);
    size_t at = (look_fontmem_used + 3) & ~(size_t)3;
    if (sz < 36 || at + (size_t)sz > LOOK_FONTMEM) {
        rb->close(fd);
        return false;
    }
    unsigned char *b = look_fontmem + at;
    bool got = rb->read(fd, b, sz) == sz;
    rb->close(fd);
    if (!got || b[0] != 'R' || b[1] != 'B' || b[2] != '1' || b[3] != '2')
        return false;
    struct sfont *f = &look_sf[lf];
    f->maxwidth = sf_u16(b + 4);
    f->height = sf_u16(b + 6);
    f->ascent = sf_u16(b + 8);
    unsigned depth = sf_u16(b + 10);
    f->first = sf_u32(b + 12);
    f->defch = sf_u32(b + 16);
    f->size = sf_u32(b + 20);
    uint32_t nbits = sf_u32(b + 24), noff = sf_u32(b + 28), nwid = sf_u32(b + 32);
    if (depth != 1 || !noff)               /* 4-bit and proportional only */
        return false;
    size_t q = 36 + nbits;
    f->bits = b + 36;
    f->off16 = NULL;
    f->off32 = NULL;
    if (nbits < 0xFFDB) {                  /* as font_load_in_memory */
        q = (q + 1) & ~(size_t)1;
        f->off16 = (const uint16_t *)(b + q);
        q += noff * 2;
    } else {
        q = (q + 3) & ~(size_t)3;
        f->off32 = (const uint32_t *)(b + q);
        q += noff * 4;
    }
    f->width = nwid ? b + q : NULL;
    q += nwid;
    if (q > (size_t)sz)
        return false;
    look_fontmem_used = at + sz;
    return true;
}

/* a look font, loaded on first use (only what the active look draws);
 * -1 if it isn't there */
static int look_font_get(int lf)
{
    if (!(look_tried & (1u << lf))) {
        look_font[lf] = sf_load(lf) ? lf : -1;
        look_tried |= 1u << lf;
    }
    return look_font[lf];
}

/* the memory is Spun's own: leaving just forgets the fonts */
static void look_fonts_unload(void)
{
    look_tried = 0;
    look_fontmem_used = 0;
}

/* every font in `mask` present? (else the page stays Classic) */
static bool look_fonts_ok(unsigned mask)
{
    for (int i = 0; i < LF_N; i++)
        if ((mask & (1u << i)) && look_font_get(i) < 0)
            return false;
    return true;
}

/* ---- the screen and its still copy ---- */
static fb_data look_bg[LCD_WIDTH * LCD_HEIGHT];

/* ---- page morph (2026-11-30) ----
 * A page change flows instead of wiping: the background colours slide from
 * the old page's to the new one's, Poster's discs glide to their new spots,
 * the old page's text fades out and the new still layer fades in. Pages
 * record what they draw into morph_cur; look_page keeps the old frame. */
#define MORPH_MS    450
#define MORPH_DISCS 2
/* #define MORPH_FPS_LOG 1   test builds only: frames per morph -> /.rockbox/spun_morph.log */
struct morph_desc {
    int kind;                       /* 0 none, 1 Bold, 2 Poster */
    int g0[3], g1[3];               /* Bold: gradient top, bottom */
    unsigned bg;                    /* Poster: page colour */
    int nd;                         /* Poster: discs, in drawing order */
    struct { int cx, cy, r; unsigned c; } d[MORPH_DISCS];
};
static struct morph_desc morph_cur, morph_prev;
static fb_data look_prev[LCD_WIDTH * LCD_HEIGHT];   /* the old page's last frame */
static bool morph_pending;        /* look_page kept a frame for present_card */
static bool morph_disc_full;      /* the morph left the discs in place */

static void morph_disc_note(int cx, int cy, int r, unsigned c)
{
    if (morph_cur.kind != 2)
        return;
    for (int i = 0; i < morph_cur.nd; i++)
        if (morph_cur.d[i].cx == cx && morph_cur.d[i].cy == cy && morph_cur.d[i].r == r)
            return;
    if (morph_cur.nd < MORPH_DISCS) {
        morph_cur.d[morph_cur.nd].cx = cx;
        morph_cur.d[morph_cur.nd].cy = cy;
        morph_cur.d[morph_cur.nd].r = r;
        morph_cur.d[morph_cur.nd].c = c;
        morph_cur.nd++;
    }
}

static fb_data *look_fb(ptrdiff_t *stride)
{
    struct viewport *vp = rb->lcd_set_viewport(NULL);
    if (!vp || !vp->buffer || !vp->buffer->fb_ptr)
        return NULL;
    *stride = LCD_NATIVE_STRIDE(vp->buffer->stride);
    return vp->buffer->fb_ptr;
}

static void look_snap(void)
{
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return;
    for (int y = 0; y < LCD_HEIGHT; y++)
        rb->memcpy(&look_bg[y * LCD_WIDTH], fb + y * st, LCD_WIDTH * sizeof(fb_data));
}

static void look_restore(int x, int y, int w, int h)
{
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_WIDTH) w = LCD_WIDTH - x;
    if (y + h > LCD_HEIGHT) h = LCD_HEIGHT - y;
    for (int r = y; r < y + h; r++)
        rb->memcpy(fb + r * st + x, &look_bg[r * LCD_WIDTH + x], w * sizeof(fb_data));
}

static inline fb_data look_mix(fb_data under, unsigned col, int a)
{
    return FB_SCALARPACK(blend565(FB_UNPACK_SCALAR_LCD(under), col, a));
}

/* integer square root by bits: no division (the iPod's ARM has none in
 * hardware, so Newton's method costs a loop of software divides) */
static int look_isqrt(unsigned long v)
{
    unsigned long res = 0, bit = 1UL << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= res + bit) {
            v -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (int)res;
}

/* half the width of a radius-r16 disc at vertical offset dy16 (1/16 px) */
static long look_hw(long r16, long dy16)
{
    long v = r16 * r16 - dy16 * dy16;
    return v > 0 ? look_isqrt((unsigned long)v) : 0;
}

/* filled disc, smooth-edged, straight into the framebuffer over whatever
 * is there; alpha 0..256. Two square roots per row: Classic's draw_disc
 * takes a divide-heavy square root plus two system calls per PIXEL, which
 * made a big Poster disc cost ~0.4 s a frame on the iPod. Each row's span
 * is known at its top and bottom edge; pixels inside both are solid, the
 * ones between the two get a linear ramp (which also smooths the flat
 * top and bottom of the circle). */
static void look_disc(int cx, int cy, int r, unsigned col, int alpha)
{
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb || r <= 0 || alpha <= 0)
        return;
    fb_data ink = FB_SCALARPACK(col);
    long r16 = (long)r * 16, cx16 = (long)cx * 16 + 8, cy16 = (long)cy * 16 + 8;
    int y0 = cy - r - 1 < 0 ? 0 : cy - r - 1;
    int y1 = cy + r + 1 >= LCD_HEIGHT ? LCD_HEIGHT - 1 : cy + r + 1;
    for (int y = y0; y <= y1; y++) {
        long t16 = (long)y * 16 - cy16, b16 = t16 + 16;
        long ht = look_hw(r16, t16), hb = look_hw(r16, b16);
        long inner = ht < hb ? ht : hb;
        long outer = (t16 < 0 && b16 > 0) ? r16 : (ht > hb ? ht : hb);
        if (outer <= 0)
            continue;
        long ramp = outer - inner + 16;
        int x0 = (int)((cx16 - outer - 8) >> 4), x1 = (int)((cx16 + outer + 8) >> 4);
        if (x0 < 0) x0 = 0;
        if (x1 >= LCD_WIDTH) x1 = LCD_WIDTH - 1;
        fb_data *row = fb + y * st;
        for (int x = x0; x <= x1; x++) {
            long d = (long)x * 16 + 8 - cx16;
            if (d < 0) d = -d;
            int cov;
            if (d <= inner - 8)
                cov = 256;
            else if (d >= outer + 8)
                continue;
            else
                cov = (int)((outer + 8 - d) * 256 / ramp);
            if (alpha < 256)
                cov = cov * alpha >> 8;
            if (cov >= 256)
                row[x] = ink;
            else if (cov > 0)
                row[x] = look_mix(row[x], col, cov);
        }
    }
}

/* 16-bit colour bands smooth gradients into visible steps: a 4x4 ordered
 * dither spreads each step over neighbouring pixels instead */
static const unsigned char look_bayer[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static inline fb_data look_dith(int r, int g, int b, int x, int y)
{
    int t = look_bayer[y & 3][x & 3];               /* 0..15 */
    r += t >> 1; g += t >> 2; b += t >> 1;          /* < one 5/6/5-bit step */
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return FB_SCALARPACK(LCD_RGBPACK(r, g, b));
}

/* full-screen vertical gradient, dithered (8-bit colours top -> bottom) */
static void look_vgrad(int r0, int g0, int b0, int r1, int g1, int b1)
{
    morph_cur.kind = 1;              /* Bold's background, for the morph */
    morph_cur.nd = 0;
    morph_cur.g0[0] = r0; morph_cur.g0[1] = g0; morph_cur.g0[2] = b0;
    morph_cur.g1[0] = r1; morph_cur.g1[1] = g1; morph_cur.g1[2] = b1;
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return;
    for (int y = 0; y < LCD_HEIGHT; y++) {
        int r = r0 + (r1 - r0) * y / (LCD_HEIGHT - 1);
        int g = g0 + (g1 - g0) * y / (LCD_HEIGHT - 1);
        int b = b0 + (b1 - b0) * y / (LCD_HEIGHT - 1);
        fb_data *row = fb + y * st;
        for (int x = 0; x < LCD_WIDTH; x++)
            row[x] = look_dith(r, g, b, x, y);
    }
}

/* soft round light of colour (cr,cg,cb): alpha amax (0..256) at the
 * centre, 0 at radius r; dithered */
static void look_glow(int cx, int cy, int r, int cr, int cg, int cb, int amax)
{
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return;
    long r2 = (long)r * r;
    int y0 = cy - r < 0 ? 0 : cy - r, y1 = cy + r > LCD_HEIGHT ? LCD_HEIGHT : cy + r;
    int x0 = cx - r < 0 ? 0 : cx - r, x1 = cx + r > LCD_WIDTH ? LCD_WIDTH : cx + r;
    for (int y = y0; y < y1; y++) {
        long dy2 = (long)(y - cy) * (y - cy);
        fb_data *row = fb + y * st;
        for (int x = x0; x < x1; x++) {
            long d2 = dy2 + (long)(x - cx) * (x - cx);
            if (d2 >= r2)
                continue;
            int t = 256 - (int)(d2 * 256 / r2);
            int a = ((t * t) >> 8) * amax >> 8;
            unsigned u = FB_UNPACK_SCALAR_LCD(row[x]);
            int ur = RGB_UNPACK_RED(u), ug = RGB_UNPACK_GREEN(u), ub = RGB_UNPACK_BLUE(u);
            row[x] = look_dith(ur + (cr - ur) * a / 256, ug + (cg - ug) * a / 256,
                               ub + (cb - ub) * a / 256, x, y);
        }
    }
}

/* filled rectangle, alpha a (256 = solid), corners rounded by r (0..3) on
 * the top and/or bottom: the edge pixels of the round get half alpha */
static void look_rect(int x, int y, int w, int h, unsigned col, int a,
                      int rtop, int rbot)
{
    static const signed char inset[4][3] = {
        {0, 0, 0}, {1, 0, 0}, {1, 0, 0}, {2, 1, 0} };
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb || w <= 0 || h <= 0)
        return;
    for (int k = 0; k < h; k++) {
        int yy = y + k;
        if (yy < 0 || yy >= LCD_HEIGHT)
            continue;
        int in = 0;
        if (k < 3 && rtop) in = inset[rtop][k];
        if (h - 1 - k < 3 && rbot && inset[rbot][h - 1 - k] > in)
            in = inset[rbot][h - 1 - k];
        fb_data *row = fb + yy * st;
        for (int xx = x + in; xx < x + w - in; xx++) {
            if (xx < 0 || xx >= LCD_WIDTH)
                continue;
            int aa = (in && (xx == x + in || xx == x + w - in - 1)) ? a / 2 : a;
            row[xx] = aa >= 256 ? FB_SCALARPACK(col) : look_mix(row[xx], col, aa);
        }
    }
}

/* ---- text: Spun draws the glyphs itself ----
 * 4-bit coverage per pixel, rows of `width` pixels, two per byte (low
 * nibble first), stored inverted like Rockbox's alpha bitmaps: 0 is full
 * ink, 15 is nothing. Rows outside look_clip0..look_clip1 are skipped
 * (the rolling digits' window). */
static int look_clip0 = 0, look_clip1 = LCD_HEIGHT;

/* next character of a UTF-8 string (4-byte ones, emoji, become '?') */
static unsigned sf_next(const unsigned char **s)
{
    const unsigned char *q = *s;
    unsigned c = *q++;
    if (c >= 0xF0) {
        for (int i = 0; i < 3 && (*q & 0xC0) == 0x80; i++) q++;
        c = '?';
    } else if (c >= 0xE0 && (q[0] & 0xC0) == 0x80 && (q[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((q[0] & 0x3F) << 6) | (q[1] & 0x3F);
        q += 2;
    } else if (c >= 0xC0 && (q[0] & 0xC0) == 0x80) {
        c = ((c & 0x1F) << 6) | (q[0] & 0x3F);
        q += 1;
    }
    *s = q;
    return c;
}

static int sf_index(const struct sfont *f, unsigned ch)
{
    if (ch < f->first || ch >= f->first + f->size)
        ch = f->defch;
    if (ch < f->first || ch >= f->first + f->size)
        return -1;
    return ch - f->first;
}

static int sf_cw(const struct sfont *f, int i)
{
    return f->width ? f->width[i] : f->maxwidth;
}

/* a colour from look_fade(): the fade amount rides in bits 16..24 */
#define LOOK_FADE_TAG 0x80000000u

static void sf_glyph(const struct sfont *f, int i, int x, int y, unsigned col)
{
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return;
    int fa = 256;                       /* the word's fade: 0..256 */
    if (col & LOOK_FADE_TAG) {
        fa = (int)((col >> 16) & 0x1FF);
        col &= 0xFFFF;
        if (fa <= 0)
            return;
    }
    const unsigned char *bits = f->bits + (f->off16 ? f->off16[i] : f->off32[i]);
    int w = sf_cw(f, i);
    fb_data ink = FB_SCALARPACK(col);
    for (int r = 0; r < f->height; r++) {
        int yy = y + r;
        if (yy < look_clip0 || yy >= look_clip1 || yy < 0 || yy >= LCD_HEIGHT)
            continue;
        fb_data *row = fb + yy * st;
        int k = r * w;
        for (int c = 0; c < w; c++, k++) {
            unsigned n = (k & 1) ? bits[k >> 1] >> 4 : bits[k >> 1] & 15;
            int xx = x + c;
            if (n == 15 || xx < 0 || xx >= LCD_WIDTH)
                continue;
            int a = 16 - (int)(n + (n >> 3));        /* ink 0..16 */
            if (fa < 256)                            /* over what is there */
                row[xx] = look_mix(row[xx], col, a * fa / 16);
            else
                row[xx] = a >= 16 ? ink : look_mix(row[xx], col, a * 16);
        }
    }
}

/* s with its baseline at `base`; returns the width drawn */
static int look_text(int f, int x, int base, const char *s, unsigned col)
{
    if (f < 0)
        return 0;
    const struct sfont *sf = &look_sf[f];
    const unsigned char *q = (const unsigned char *)s;
    int y = base - sf->ascent, x0 = x;
    while (*q) {
        int i = sf_index(sf, sf_next(&q));
        if (i < 0)
            continue;
        sf_glyph(sf, i, x, y, col);
        x += sf_cw(sf, i);
    }
    return x - x0;
}

static int look_width(int f, const char *s)
{
    if (f < 0)
        return 0;
    const struct sfont *sf = &look_sf[f];
    const unsigned char *q = (const unsigned char *)s;
    int w = 0;
    while (*q) {
        int i = sf_index(sf, sf_next(&q));
        if (i >= 0)
            w += sf_cw(sf, i);
    }
    return w;
}

/* letter-spaced, for the small capital labels; returns the end x */
static int look_spaced(int f, int x, int base, const char *s, int gap,
                       unsigned col)
{
    char c[2] = { 0, 0 };
    for (const char *p = s; *p; p++) {
        c[0] = *p;
        x += look_text(f, x, base, c, col) + gap;
    }
    return x - gap;
}

/* ---- timing ---- */
/* ease-out cubic, 32-bit only (no 64-bit division in plugins); fine for
 * targets up to ~8 million */
static long look_ease(long target, long t, long dur)
{
    if (t <= 0) return 0;
    if (t >= dur) return target;
    long u = (dur - t) * 256 / dur;                   /* 256 .. 0 */
    long inv = u * u / 256 * u / 256;                 /* (u/256)^3 x 256 */
    return target - target * inv / 256;
}

/* 0..256 progress of a step that starts at `from` ms and lasts `len` ms */
static int look_p(long t, long from, long len)
{
    return (int)look_ease(256, t - from, len);
}

/* ---- the months on the Minutes page ----
 * A year page shows January to December of its year; an All-time page
 * whose log fits in one calendar year does the same; a longer All-time
 * page shows the last 12 months up to the newest play. */
static const char * const look_month_name[12] = {
    "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December" };

static int look_months(unsigned long secs[12], int *first)
{
    rb->memset(secs, 0, 12 * sizeof secs[0]);
    *first = 0;
    if (!ts_max)
        return 0;
    int ymin, ymax, mmax, d;
    civil_from_days(ts_min / 86400, &ymin, &mmax, &d);
    civil_from_days(ts_max / 86400, &ymax, &mmax, &d);
    int y0 = ymax, m0 = 1;
    if (filter_year)
        y0 = filter_year;
    else if (ymin != ymax) {
        m0 = mmax - 11;
        if (m0 < 1) { m0 += 12; y0--; }
    }
    for (int k = 0; k < day_n; k++) {
        int y, m;
        civil_from_days(days[k].day, &y, &m, &d);
        int i = (y - y0) * 12 + (m - m0);
        if (i >= 0 && i < 12)
            secs[i] += days[k].secs;
    }
    *first = m0 - 1;
    return 12;
}

/* ============================================================
 *  Minutes page
 * ============================================================ */

struct look_min {
    long mins;
    unsigned long msecs[12];
    int first, peak;
    char num[24];
};

static void look_min_data(struct look_min *d)
{
    d->mins = total_seconds / 60;
    commafmt(d->mins, d->num, sizeof d->num);
    look_months(d->msecs, &d->first);
    d->peak = 0;
    for (int i = 1; i < 12; i++)
        if (d->msecs[i] > d->msecs[d->peak])
            d->peak = i;
}

/* the 12 bars; p[i] = growth 0..256 of bar i; draws the peak's value
 * once that bar has grown fully */
static void look_bars(const struct look_min *d, long t, int x0, int x1,
                      int base, int maxh, unsigned bar, int abar,
                      unsigned peakc, unsigned empty, int aempty)
{
    const int n = 12, gap = 4;
    int bw = (x1 - x0 - gap * (n - 1)) / n;
    unsigned long max = d->msecs[d->peak];
    for (int i = 0; i < n; i++) {
        int x = x0 + i * (bw + gap);
        if (!d->msecs[i] || !max) {
            look_rect(x, base - 2, bw, 2, empty, aempty, 0, 0);
            continue;
        }
        int full = (int)(d->msecs[i] * maxh / max);
        if (full < 3) full = 3;
        int h = full * look_p(t, 450 + i * 40, 500) / 256;
        if (h < 2) h = 2;
        if (i == d->peak)
            look_rect(x, base - h, bw, h, peakc, 256, 3, 0);
        else
            look_rect(x, base - h, bw, h, bar, abar, 3, 0);
    }
}

static void look_bar_labels(const struct look_min *d, int x0, int x1,
                            int base, unsigned col, unsigned peakc)
{
    static const char letters[] = "JFMAMJJASOND";
    const int n = 12, gap = 4;
    int bw = (x1 - x0 - gap * (n - 1)) / n;
    int f = look_font[LF_B13];
    for (int i = 0; i < n; i++) {
        char c[2] = { letters[(d->first + i) % 12], 0 };
        int x = x0 + i * (bw + gap);
        int w = look_width(f, c);
        look_text(f, x + (bw - w) / 2, base + 15, c,
                  i == d->peak && d->msecs[i] ? peakc : col);
    }
}

static void look_peak_label(const struct look_min *d, int x0, int x1,
                            int base, int maxh, unsigned col)
{
    const int n = 12, gap = 4;
    int bw = (x1 - x0 - gap * (n - 1)) / n;
    if (!d->msecs[d->peak])
        return;
    char v[16];
    commafmt((long)(d->msecs[d->peak] / 60), v, sizeof v);
    int f = look_font[LF_B13];
    int w = look_width(f, v);
    int cx = x0 + d->peak * (bw + gap) + bw / 2;
    int x = cx - w / 2;
    if (x < 4) x = 4;
    if (x + w > LCD_WIDTH - 4) x = LCD_WIDTH - 4 - w;
    look_text(f, x, base - maxh - 5, v, col);
}

/* --- Bold: dark green, big type, months as a chart, deck progress --- */

#define BOLD_INK     LCD_RGBPACK(242, 255, 248)
#define BOLD_MINT    LCD_RGBPACK(159, 240, 200)
#define BOLD_PEAK    LCD_RGBPACK(168, 245, 207)
#define BOLD_SOFT    LCD_RGBPACK(226, 250, 236)

static const struct theme bold_min_th = {
    LCD_RGBPACK(  7, 48, 45), LCD_RGBPACK( 13,106, 73),
    BOLD_INK, BOLD_PEAK, BOLD_MINT
};

/* progress through the deck: one segment per shown page */
static void look_progress(int idx, unsigned on, unsigned done, int adone,
                          unsigned todo, int atodo)
{
    int n = 0, at = 0;
    for (int i = 0; i < N_CARDS; i++) {
        if (card_hidden(i)) continue;
        if (i == idx) at = n;
        n++;
    }
    if (n < 1) return;
    const int g = 3, x0 = 8, w = LCD_WIDTH - 16;
    int sw = (w - g * (n - 1)) / n;
    for (int k = 0; k < n; k++) {
        int x = x0 + k * (sw + g);
        if (k == at) look_rect(x, 6, sw, 3, on, 256, 1, 1);
        else if (k < at) look_rect(x, 6, sw, 3, done, adone, 1, 1);
        else look_rect(x, 6, sw, 3, todo, atodo, 1, 1);
    }
}

#define BOLD_HERO_X   14
#define BOLD_HERO_B   90          /* baseline */
#define BOLD_CH_X0    16
#define BOLD_CH_X1    (LCD_WIDTH - 16)
#define BOLD_CH_BASE  210
#define BOLD_CH_H     50

static void bold_min_frame(const struct look_min *d, int fh, long t, bool full)
{
    const struct sfont *pf = &look_sf[fh];
    int top = BOLD_HERO_B - pf->ascent;
    /* the number */
    look_restore(0, top, LCD_WIDTH, pf->height);
    char b[24];
    commafmt(look_ease(d->mins, t - 100, 1200), b, sizeof b);
    look_text(fh, BOLD_HERO_X, BOLD_HERO_B, b, BOLD_INK);
    /* the chart */
    int ctop = BOLD_CH_BASE - BOLD_CH_H - 20;
    look_restore(0, ctop, LCD_WIDTH, BOLD_CH_BASE - ctop);
    look_bars(d, t, BOLD_CH_X0, BOLD_CH_X1, BOLD_CH_BASE, BOLD_CH_H,
              BOLD_SOFT, 140, BOLD_PEAK, BOLD_SOFT, 41);
    if (t >= 450 + d->peak * 40 + 500)          /* the peak bar is full */
        look_peak_label(d, BOLD_CH_X0, BOLD_CH_X1, BOLD_CH_BASE, BOLD_CH_H,
                        BOLD_PEAK);
    if (!full) {
        rb->lcd_update_rect(0, top, LCD_WIDTH, pf->height);
        rb->lcd_update_rect(0, ctop, LCD_WIDTH, BOLD_CH_BASE - ctop);
    }
}

static int bold_minutes(int idx, int dir)
{
    const struct theme *th = &bold_min_th;
    struct look_min d;
    look_min_data(&d);
    int fh = look_font[LF_HERO70];

    /* the still layer */
    look_vgrad(7, 48, 45, 13, 106, 73);              /* = bold_min_th */
    look_glow(276, 36, 120, 120, 245, 180, 56);
    look_glow(24, 214, 90, 255, 255, 255, 18);
    look_progress(idx, BOLD_PEAK, BOLD_SOFT, 140, BOLD_SOFT, 46);
    look_spaced(look_font[LF_B13], 16, 32, "YOU LISTENED FOR", 2, BOLD_MINT);
    look_text(look_font[LF_B20], 16, 114, "minutes", BOLD_INK);
    char hrs[40], hn[16];
    commafmt(d.mins / 60, hn, sizeof hn);
    rb->snprintf(hrs, sizeof hrs, "about %s hours", hn);
    look_text(look_font[LF_S15], 16, 134, hrs,
              blend565(grad_at(th, 128), BOLD_SOFT, 200));
    look_bar_labels(&d, BOLD_CH_X0, BOLD_CH_X1, BOLD_CH_BASE,
                    blend565(grad_at(th, 222), BOLD_SOFT, 160), BOLD_PEAK);
    look_snap();

    if (export_mode) {
        bold_min_frame(&d, fh, 100000, true);
        present_card(0);
        return 0;
    }
    bold_min_frame(&d, fh, 0, true);
    present_card(dir);

    const long dur = 450 + 11 * 40 + 500 + 50;      /* last bar done */
    long start = *rb->current_tick;
    for (;;) {
        long t = (*rb->current_tick - start) * 1000 / HZ;
        bold_min_frame(&d, fh, t, false);
        if (t >= dur)
            return 0;
        int btn = rb->button_get_w_tmo(HZ / 30 > 0 ? HZ / 30 : 1);
        if (nav_button(btn)) {
            bold_min_frame(&d, fh, 100000, false);
            return btn;
        }
    }
}

/* --- Poster: a light page, one big shape, rolling digits --- */

#define POST_BG      LCD_RGBPACK(227, 245, 233)
#define POST_INK     LCD_RGBPACK( 10,  42,  30)
#define POST_GREEN   LCD_RGBPACK( 29, 179, 111)
#define POST_DARK    LCD_RGBPACK( 14,  90,  60)
#define POST_WORD    LCD_RGBPACK( 19, 148,  90)

#define POST_NUM_B   122
#define POST_NUM_X   12

/* ease-out-back of 0..256: overshoots ~10%, settles on 256.
 * 1 + 2.4 v^3 + 1.4 v^2 for v = progress - 1 */
static int look_back(long t, long from, long len)
{
    if (t <= from) return 0;
    if (t >= from + len) return 256;
    long v = (t - from) * 256 / len - 256;            /* -256 .. 0 */
    long v2 = v * v / 256;                            /* 0 .. 256 */
    long v3 = v2 * v / 256;                           /* -256 .. 0 */
    return (int)(256 + 614 * v3 / 256 + 358 * v2 / 256);
}

/* a number whose digits each roll up from 0 to themselves; anything that
 * isn't a digit (, % :) stays put and appears whole once they've landed.
 * Digits are proportional (a "1" is much narrower than a "0"), so each
 * digit's slot is as wide as what's rolling through it right now: the
 * width slides from one digit to the next as it rolls, and the number
 * settles at its real width. Nothing overlaps, nothing is cut. */
static void look_roll(int f, int x0, int base, const char *s, long t,
                      unsigned ink)
{
    const struct sfont *pf = &look_sf[f];
    int dw[10];
    for (int d = 0; d < 10; d++) {
        char c[2] = { '0' + d, 0 };
        dw[d] = look_width(f, c);
    }
    /* the window the digits roll through: glyph top to just below the
     * baseline (digits have no descent) */
    look_clip0 = base - pf->ascent + 4;
    look_clip1 = base + 2;
    int x = x0, k = 0;
    int lh = pf->height * 92 / 100;
    int sx[8], ns = 0;
    char sc[8];
    for (const char *p = s; *p; p++) {
        char c[2] = { *p, 0 };
        if (*p < '0' || *p > '9') {
            if (ns < 8) { sx[ns] = x; sc[ns] = *p; ns++; }
            x += look_width(f, c);
            continue;
        }
        int dgt = *p - '0';
        long roll = (long)dgt * look_p(t, 150 + k * 80, 900);   /* x256 */
        int lo = roll / 256, frac = roll % 256;
        int hi = lo < 9 ? lo + 1 : 9;
        int slot = dw[lo] + (dw[hi] - dw[lo]) * frac / 256;
        c[0] = '0' + lo;
        look_text(f, x + (slot - dw[lo]) / 2, base - frac * lh / 256, c, ink);
        if (frac && lo < 9) {
            c[0] = '0' + hi;
            look_text(f, x + (slot - dw[hi]) / 2, base + (256 - frac) * lh / 256, c, ink);
        }
        x += slot;
        k++;
    }
    look_clip0 = 0;
    look_clip1 = LCD_HEIGHT;
    if (t >= 900)
        for (int i = 0; i < ns; i++) {
            char c[2] = { sc[i], 0 };
            look_text(f, sx[i], base, c, ink);
        }
}
#define post_number(f, s, t) look_roll((f), POST_NUM_X, POST_NUM_B, (s), (t), POST_INK)

static void post_min_frame(const struct look_min *d, int fnum, long t)
{
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    morph_disc_note(266, 60, 118, POST_GREEN);
    int r1 = morph_disc_full ? 118 : 118 * look_back(t, 0, 600) / 256;
    if (r1 > 1)
        look_disc(266, 60, r1, POST_GREEN, 256);
    /* a corner accent, kept below the text lines (dark ink on dark green
     * doesn't read) */
    morph_disc_note(22, 262, 44, POST_DARK);
    int r2 = morph_disc_full ? 44 : 44 * look_p(t, 200, 600) / 256;
    if (r2 > 1)
        look_disc(22, 262, r2, POST_DARK, 256);
    look_spaced(look_font[LF_B13], 16, 30, "YOU LISTENED FOR", 2, POST_INK);
    post_number(fnum, d->num, t);

    int a = look_p(t, 750, 400);
    if (a > 0)
        look_spaced(look_font[LF_HEAD29], 16 - 40 * (256 - a) / 256, 158,
                    "MINUTES", 2, blend565(POST_BG, POST_WORD, a));
    int a2 = look_p(t, 1050, 350);
    if (a2 > 0) {
        char l1[64], l2[64], v[16], hn[16];
        commafmt(d->mins / 60, hn, sizeof hn);
        rb->snprintf(l1, sizeof l1, "That's %s hours across %d days.", hn, day_n);
        commafmt((long)(d->msecs[d->peak] / 60), v, sizeof v);
        rb->snprintf(l2, sizeof l2, "Biggest month: %s, %s minutes.",
                     look_month_name[(d->first + d->peak) % 12], v);
        unsigned c = blend565(POST_BG, POST_INK, a2);
        look_text(look_font[LF_S15], 16, 194, l1, c);
        if (d->msecs[d->peak])
            look_text(look_font[LF_S15], 16, 213, l2, c);
    }
}

static int poster_minutes(int idx, int dir)
{
    (void)idx;
    struct look_min d;
    look_min_data(&d);
    /* the biggest numbers fall back to the smaller digits */
    int fnum = look_font[LF_HERO87];
    if (look_width(fnum, d.num) > LCD_WIDTH - 2 * POST_NUM_X)
        fnum = look_font[LF_HERO70];

    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_set_foreground(POST_BG);
    rb->lcd_fillrect(0, 0, LCD_WIDTH, LCD_HEIGHT);
    morph_cur.kind = 2;
    morph_cur.bg = POST_BG;
    morph_cur.nd = 0;
    look_snap();

    if (export_mode) {
        post_min_frame(&d, fnum, 100000);
        present_card(0);
        return 0;
    }
    post_min_frame(&d, fnum, 0);
    present_card(dir);

    const long dur = 1450;
    long start = *rb->current_tick;
    for (;;) {
        long t = (*rb->current_tick - start) * 1000 / HZ;
        post_min_frame(&d, fnum, t);
        rb->lcd_update();
        if (t >= dur)
            return 0;
        int btn = rb->button_get_w_tmo(HZ / 30 > 0 ? HZ / 30 : 1);
        if (nav_button(btn)) {
            post_min_frame(&d, fnum, 100000);
            rb->lcd_update();
            return btn;
        }
    }
}

/* ============================================================
 *  Every other page. Shared pieces first.
 * ============================================================ */

#define LOOK_END   100000L
#define LOOK_WHITE LCD_RGBPACK(255, 255, 255)

/* per-page colours, taken from the page's Classic theme */
struct look_pal {
    int g0[3], g1[3], glow[3];          /* Bold: gradient top, bottom; glow */
    unsigned ink, soft, accent, peak;   /* Bold: text and marks            */
    unsigned bg, pink, shape, word;     /* Poster: page, ink, shape, words */
};

static void look_rgb3(unsigned c, int o[3])
{
    o[0] = RGB_UNPACK_RED(c);
    o[1] = RGB_UNPACK_GREEN(c);
    o[2] = RGB_UNPACK_BLUE(c);
}

static int look_lum(unsigned c)
{
    int o[3];
    look_rgb3(c, o);
    return (o[0] * 77 + o[1] * 150 + o[2] * 29) >> 8;
}

static unsigned look_dark(unsigned c, int k)        /* towards black, k/256 */
{
    int o[3];
    look_rgb3(c, o);
    return LCD_RGBPACK(o[0] * k / 256, o[1] * k / 256, o[2] * k / 256);
}

static void look_pal_theme(const struct theme *th, struct look_pal *p)
{
    int b0[3], b1[3], n1[3];
    look_rgb3(th->bg0, b0);
    look_rgb3(th->bg1, b1);
    look_rgb3(th->num1, n1);
    for (int k = 0; k < 3; k++) {
        p->g0[k] = b0[k] * 120 / 256;
        p->g1[k] = b1[k] * 175 / 256;
        p->glow[k] = n1[k];
    }
    p->accent = th->accent;
    p->peak = blend565(th->num1, LOOK_WHITE, 90);
    p->soft = blend565(LOOK_WHITE, th->accent, 70);
    p->ink = blend565(LOOK_WHITE, th->num0, 40);

    /* Poster: the brighter Classic colour is the shape (dark themes use
     * their accent instead), a whisper of it tints the page, the darker
     * one becomes the ink */
    bool b0hi = look_lum(th->bg0) >= look_lum(th->bg1);
    unsigned hi = b0hi ? th->bg0 : th->bg1, lo = b0hi ? th->bg1 : th->bg0;
    p->shape = look_lum(hi) >= 60 ? hi : th->accent;
    for (int k = 0; k < 4 && look_lum(p->shape) < 125; k++)
        p->shape = blend565(p->shape, LOOK_WHITE, 48);   /* ink must read on it */
    p->bg = blend565(LOOK_WHITE, p->shape, 30);
    p->pink = look_dark(lo, 110);
    if (look_lum(p->pink) > 45)
        p->pink = look_dark(p->pink, 128);
    p->word = look_dark(p->shape, look_lum(p->shape) > 140 ? 140 : 205);
}

static void look_pal_for(int idx, struct look_pal *p)
{
    look_pal_theme(&themes[idx], p);
}

static unsigned bold_at(const struct look_pal *p, int y)
{
    int c[3];
    for (int k = 0; k < 3; k++)
        c[k] = p->g0[k] + (p->g1[k] - p->g0[k]) * y / (LCD_HEIGHT - 1);
    return LCD_RGBPACK(c[0], c[1], c[2]);
}

/* text colour c faded in by a (0..256): the letters blend over whatever is
 * on screen (glows, discs), not over the plain page colour. Text only. */
static unsigned look_fade(const struct look_pal *p, int y, unsigned c, int a)
{
    (void)p;
    (void)y;
    if (a >= 256)
        return c;
    if (a < 0)
        a = 0;
    return (c & 0xFFFF) | LOOK_FADE_TAG | ((unsigned)a << 16);
}

static void bold_base(const struct look_pal *p, int idx, const char *kick,
                      unsigned kc)
{
    look_vgrad(p->g0[0], p->g0[1], p->g0[2], p->g1[0], p->g1[1], p->g1[2]);
    look_glow(276, 36, 120, p->glow[0], p->glow[1], p->glow[2], 48);
    look_glow(24, 214, 90, 255, 255, 255, 16);
    if (idx != CARD_YEAR)       /* its week bars are its strip: no dashes */
        look_progress(idx, p->peak, p->soft, 140, p->soft, 46);
    look_spaced(look_font[LF_B13], 16, 32, kick, 2, kc);
}

static void post_fill(const struct look_pal *p)
{
    morph_cur.kind = 2;              /* Poster's page, for the morph */
    morph_cur.bg = p->bg;
    morph_cur.nd = 0;
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_set_foreground(p->bg);
    rb->lcd_fillrect(0, 0, LCD_WIDTH, LCD_HEIGHT);
}

/* Poster's shape: a disc growing in with a little overshoot from `from` ms */
static void post_disc(const struct look_pal *p, int cx, int cy, int r,
                      unsigned c, long t, long from)
{
    (void)p;
    morph_disc_note(cx, cy, r, c);
    int rr = morph_disc_full ? r : r * look_back(t, from, 600) / 256;
    if (rr > 1)
        look_disc(cx, cy, rr, c, 256);
}

/* s cut to maxw px in font f, ending in ".." (whole UTF-8 characters) */
static void look_fit(int f, const char *s, int maxw, char *out, int sz)
{
    rb->strlcpy(out, s, sz);
    if (look_width(f, out) <= maxw)
        return;
    int dots = look_width(f, "..");
    int len = rb->strlen(out);
    while (len > 0) {
        do { len--; } while (len > 0 && (out[len] & 0xC0) == 0x80);
        out[len] = '\0';
        if (look_width(f, out) + dots <= maxw)
            break;
    }
    rb->strlcat(out, "..", sz);
}

static void look_upper(const char *s, char *out, int sz)
{
    int i = 0;
    for (; s[i] && i < sz - 1; i++)
        out[i] = (s[i] >= 'a' && s[i] <= 'z') ? s[i] - 32 : s[i];
    out[i] = '\0';
}

/* the page's animation: the caller drew the still layer; fn(ctx, t) puts
 * the still copy back and draws everything that moves at t ms */
typedef void (*look_fn)(const void *ctx, long t);

static int look_run(look_fn fn, const void *ctx, long dur, int dir)
{
    look_snap();
    if (export_mode) {
        fn(ctx, LOOK_END);
        present_card(0);
        return 0;
    }
    fn(ctx, 0);
    present_card(dir);
    long start = *rb->current_tick;
    for (;;) {
        long t = (*rb->current_tick - start) * 1000 / HZ;
        fn(ctx, t);
        rb->lcd_update();
        if (t >= dur)
            return 0;
        int btn = rb->button_get_w_tmo(HZ / 30 > 0 ? HZ / 30 : 1);
        if (nav_button(btn)) {
            fn(ctx, LOOK_END);
            rb->lcd_update();
            return btn;
        }
    }
}

/* the big number: a count-up (Bold) or rolling digits (Poster). `fixed`
 * (a year, a time) is shown as it is instead of counting */
#define BOLD_NUM_B 96
static int look_bold_nb = BOLD_NUM_B;            /* Bold number baseline */
static void look_hero_num(const struct look_pal *p, long num, const char *suffix,
                          const char *fixed, unsigned col, long t, int pbase)
{
    char s[24];
    if (fixed)
        rb->strlcpy(s, fixed, sizeof s);
    else {
        commafmt(num, s, sizeof s);
        if (suffix)
            rb->strlcat(s, suffix, sizeof s);
    }
    if (spun_cfg.look == LOOK_BOLD) {
        if (!fixed) {
            commafmt(look_ease(num, t - 100, 1200), s, sizeof s);
            if (suffix)
                rb->strlcat(s, suffix, sizeof s);
        }
        look_text(look_font[LF_HERO70], 14, look_bold_nb, s,
                  fixed ? look_fade(p, look_bold_nb - 20, col, look_p(t, 0, 500)) : col);
    } else {
        int f = look_font[LF_HERO87];
        if (look_width(f, s) > LCD_WIDTH - 24)
            f = look_font[LF_HERO70];
        look_roll(f, 12, pbase, s, t, col);
    }
}

/* ---- hero pages: a big number, a word, a few lines ---- */
struct hero_page {
    const struct look_pal *p;
    bool intro;                 /* the first page: Bold sits it lower */
    const char *kick;
    unsigned kc;                /* kicker colour; 0 = the page's own */
    long num;
    const char *suffix, *fixed;
    unsigned nc;                /* number colour; 0 = the page's own */
    const char *word;
    unsigned wc;
    char line[4][64];
    unsigned lc[4];             /* 0 = normal, else this colour */
    int nlines;
};

static void hero_frame(const void *v, long t)
{
    const struct hero_page *h = v;
    const struct look_pal *p = h->p;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    bool bold = spun_cfg.look == LOOK_BOLD;
    char up[48];
    int wf = look_font[LF_HEAD29];
    up[0] = '\0';
    if (h->word) {
        look_upper(h->word, up, sizeof up);
        if (look_width(wf, up) + 2 * (int)rb->strlen(up) > LCD_WIDTH - 24)
            wf = look_font[LF_B20];
    }
    if (!bold) {
        /* the disc stays clear of a long headline */
        int ww = up[0] ? look_width(wf, up) + 2 * (int)rb->strlen(up) : 0;
        if (16 + ww > 150)
            post_disc(p, 278, 34, 92, p->shape, t, 0);
        else
            post_disc(p, 266, 60, 118, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, h->kick, 2, h->kc ? h->kc : p->pink);
    }
    look_bold_nb = h->intro ? 128 : BOLD_NUM_B;
    look_hero_num(p, h->num, h->suffix, h->fixed,
                  h->nc ? h->nc : (bold ? p->ink : p->pink), t, 122);
    look_bold_nb = BOLD_NUM_B;

    if (h->word) {
        int a = look_p(t, 650, 400);
        if (bold) {
            int wy = h->intro ? 154 : 122;
            look_text(look_font[LF_B20], 16, wy, h->word,
                      look_fade(p, wy - 6, h->wc ? h->wc : p->ink, a));
        } else if (a > 0) {
            look_spaced(wf, 16 - 40 * (256 - a) / 256, 158, up, 2,
                        blend565(p->bg, h->wc ? h->wc : p->word, a));
        }
    }
    for (int i = 0; i < h->nlines; i++) {
        int a = look_p(t, 900 + i * 120, 350);
        if (a <= 0)
            continue;
        int y = bold ? 150 + i * 21
                     : h->nlines > 3 ? 180 + i * 18 : 190 + i * 19;
        if (bold && h->intro)
            y = i == h->nlines - 1 ? 226 : 180 + i * 21;
        unsigned c = h->lc[i] ? h->lc[i]
                   : (i == 0 ? (bold ? p->soft : p->pink)
                             : (bold ? blend565(bold_at(p, y), p->soft, 190)
                                     : blend565(p->bg, p->pink, 200)));
        char fb[64];
        look_fit(look_font[LF_S15], h->line[i], LCD_WIDTH - 32, fb, sizeof fb);
        look_text(look_font[LF_S15], 16, y, fb, look_fade(p, y, c, a));
    }
}

static void hero_init(struct hero_page *h, const struct look_pal *p,
                      const char *kick)
{
    rb->memset(h, 0, sizeof *h);
    h->p = p;
    h->kick = kick;
}

static int hero_line(struct hero_page *h, unsigned c, const char *fmt, ...)
{
    if (h->nlines >= 4)
        return 0;
    va_list ap;
    va_start(ap, fmt);
    rb->vsnprintf(h->line[h->nlines], sizeof h->line[0], fmt, ap);
    va_end(ap);
    h->lc[h->nlines++] = c;
    return 1;
}

static int hero_show(int idx, int dir, struct hero_page *h)
{
    const struct look_pal *p = h->p;
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(p, idx, h->kick, h->kc ? h->kc : p->accent);
    else
        post_fill(p);
    return look_run(hero_frame, h, 900 + 4 * 120 + 350, dir);
}

/* ---- top-5 lists ---- */
struct look_list {
    const struct look_pal *p;
    int n, maxv, val[5];
    const char *name[5];
    const struct bitmap *cov[5];
    const char *kick, *empty;
};

#define LIST_Y0 46
#define LIST_RH 35

static void list_frame(const void *v, long t)
{
    const struct look_list *L = v;
    const struct look_pal *p = L->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 300, 4, 92, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, L->kick, 2, p->pink);
    }
    if (!L->n) {
        int a = look_p(t, 100, 300);
        look_text(look_font[LF_B20], 16, 112, L->empty,
                  look_fade(p, 106, bold ? p->ink : p->pink, a));
        return;
    }
    for (int i = 0; i < L->n; i++) {
        int y = LIST_Y0 + i * LIST_RH;
        int a = look_p(t, 100 + i * 90, 300);
        if (a <= 0)
            continue;
        char vb[16], nb[64];
        commafmt(L->val[i], vb, sizeof vb);
        int vx = LCD_WIDTH - 16 - look_width(look_font[LF_B13], vb);
        int nx = 46;
        if (L->cov[i]) {
            nx = 50;
            if (a > 128) {
                const struct bitmap *c = L->cov[i];
                rb->lcd_set_drawmode(DRMODE_SOLID);
                rb->lcd_bitmap((const fb_data *)c->data,
                               10 + (ART_PX - c->width) / 2,
                               y + 2 + (ART_PX - c->height) / 2,
                               c->width, c->height);
            }
        } else {
            char rk[4];
            rb->snprintf(rk, sizeof rk, "%d", i + 1);
            if (bold)
                look_text(look_font[LF_B20], 16, y + 17, rk,
                          look_fade(p, y + 10, p->accent, a));
            else
                look_text(look_font[LF_HEAD29], 14, y + 24, rk,
                          look_fade(p, y + 10, p->word, a));
        }
        look_fit(look_font[LF_S15], L->name[i], vx - 10 - nx, nb, sizeof nb);
        look_text(look_font[LF_S15], nx, y + 16, nb,
                  look_fade(p, y + 10, bold ? p->ink : p->pink, a));
        look_text(look_font[LF_B13], vx, y + 16, vb,
                  look_fade(p, y + 10, bold ? p->soft : p->pink, a * 3 / 4));
        int full = LCD_WIDTH - 16 - nx;
        int bw = (int)((long)full * L->val[i] / L->maxv)
                 * look_p(t, 200 + i * 90, 500) / 256;
        if (bw >= 4)
            look_rect(nx, y + 22, bw, 3, bold ? p->accent : p->word,
                      bold ? 200 : 256, 1, 1);
    }
}

static int look_list_page(int idx, int dir, struct htable *t, int mode,
                          const char *kick, const char *empty, bool art)
{
    struct look_pal p;
    struct look_list L;
    struct agg *list[5];
    look_pal_for(idx, &p);
    rb->memset(&L, 0, sizeof L);
    L.p = &p;
    L.kick = kick;
    L.empty = empty;
    L.n = top_n(t, list, 5, mode);
    L.maxv = 1;
    for (int i = 0; i < L.n; i++) {
        L.val[i] = agg_metric(list[i], mode);
        L.name[i] = agg_name(list[i]);
        if (L.val[i] > L.maxv)
            L.maxv = L.val[i];
        if (art && i == 0)
            album_thumbs(list, L.n, L.cov, themes[idx].accent);
    }
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, kick, p.accent);
    else
        post_fill(&p);
    return look_run(list_frame, &L, 100 + 4 * 90 + 500 + 50, dir);
}

/* ---- listening clock: the peak hour, 24 bars ---- */
struct clock_page {
    const struct look_pal *p;
    const char *kick;
    int peak, maxv;
    char at[8];
};

static void clock_frame(const void *v, long t)
{
    const struct clock_page *c = v;
    const struct look_pal *p = c->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 280, 40, 100, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, c->kick, 2, p->pink);
    }
    look_hero_num(p, 0, NULL, c->at, bold ? p->ink : p->pink, t, 112);
    int a = look_p(t, 500, 400);
    if (bold)
        look_text(look_font[LF_B20], 16, 120, "is your peak hour",
                  look_fade(p, 114, p->ink, a));
    else
        look_text(look_font[LF_B20], 16, 138, "is your peak hour",
                  look_fade(p, 132, p->word, a));
    const int x0 = 16, pitch = 12, bw = 10, base = 208, maxh = bold ? 56 : 48;
    for (int i = 0; i < 24; i++) {
        int full = (int)((long)hour_hist[i] * maxh / c->maxv);
        if (hour_hist[i] && full < 2)
            full = 2;
        int h = full * look_p(t, 300 + i * 25, 450) / 256;
        int x = x0 + i * pitch;
        if (!hour_hist[i]) {
            look_rect(x, base - 2, bw, 2, bold ? p->soft : p->pink, 40, 0, 0);
        } else if (h > 0) {
            if (i == c->peak)
                look_rect(x, base - h, bw, h, bold ? p->peak : p->shape, 256, 2, 0);
            else
                look_rect(x, base - h, bw, h, bold ? p->soft : p->pink,
                          bold ? 130 : 110, 2, 0);
        }
    }
    static const char * const lab[4] = { "0", "6", "12", "18" };
    for (int k = 0; k < 4; k++) {
        int x = x0 + k * 6 * pitch;
        look_text(look_font[LF_B13], x + (bw - look_width(look_font[LF_B13], lab[k])) / 2,
                  base + 15, lab[k],
                  bold ? blend565(bold_at(p, base + 8), p->soft, 160) : p->pink);
    }
}

static int look_clock(int idx, int dir)
{
    struct look_pal p;
    struct clock_page c;
    look_pal_for(idx, &p);
    c.p = &p;
    c.kick = "YOUR LISTENING CLOCK";
    c.peak = 0;
    c.maxv = 1;
    for (int i = 0; i < 24; i++) {
        if (hour_hist[i] > hour_hist[c.peak]) c.peak = i;
        if (hour_hist[i] > c.maxv) c.maxv = hour_hist[i];
    }
    rb->snprintf(c.at, sizeof c.at, "%02d:00", c.peak);
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, c.kick, p.accent);
    else
        post_fill(&p);
    return look_run(clock_frame, &c, 300 + 23 * 25 + 450 + 50, dir);
}

/* ---- your year so far: how far in, a bar for every week ---- */
static void look_week_range(int wi, char *out, size_t sz);

struct year_page {
    const struct look_pal *p;
    const char *kick;
    unsigned kc;
    int cursor;                 /* the browser's week, -1 = not browsing */
    int pct, active, streak;
    unsigned maxw;
    char of[40];
};

static void year_frame(const void *v, long t)
{
    const struct year_page *y = v;
    const struct look_pal *p = y->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 280, 40, 100, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, y->kick, 2, y->kc ? y->kc : p->pink);
    }
    look_hero_num(p, y->pct, "%", NULL, bold ? p->ink : p->pink, t, 112);
    int a = look_p(t, 600, 400);
    look_text(look_font[LF_B20], 16, bold ? 120 : 136, y->of,
              look_fade(p, 114, bold ? p->ink : p->word, a));

    /* the weeks: height = minutes, colour = tier (gold superweek and up) */
    int cur = year_cur_week();
    int pitch = (LCD_WIDTH - 32) / n_weeks, bw = pitch - 1;
    int x0 = (LCD_WIDTH - pitch * n_weeks) / 2, base = 180, maxh = 30;
    for (int i = 0; i < n_weeks; i++) {
        int x = x0 + i * pitch;
        int full = y->maxw ? (int)((unsigned long)week_secs[i] * maxh / y->maxw) : 0;
        if (week_secs[i] && full < 3)
            full = 3;
        int h = full * look_p(t, 200 + i * 15, 400) / 256;
        int tier = week_tier(week_secs[i]);
        unsigned c;
        int al = 256;
        if (tier >= 1)
            c = tier_col[tier];
        else if (week_secs[i] >= WEEK_ACTIVE_SECS)
            c = bold ? p->accent : p->shape;
        else {
            c = bold ? p->soft : p->pink;
            al = (cur >= 0 && i <= cur) ? 70 : 28;
        }
        if (h >= 2)
            look_rect(x, base - h, bw, h, c, al, 1, 0);
        else
            look_rect(x, base - 2, bw, 2, c, al < 256 ? al : 120, 0, 0);
        if (i == y->cursor) {               /* the browser's frame */
            unsigned fc = bold ? LOOK_WHITE : p->pink;
            int fx = x - 2, fy = base - maxh - 4, fw = bw + 4, fh = maxh + 8;
            look_rect(fx, fy, fw, 1, fc, 256, 0, 0);
            look_rect(fx, fy + fh - 1, fw, 1, fc, 256, 0, 0);
            look_rect(fx, fy, 1, fh, fc, 256, 0, 0);
            look_rect(fx + fw - 1, fy, 1, fh, fc, 256, 0, 0);
        }
    }
    if (y->cursor >= 0) {                   /* the hovered week, instead */
        char rng[40], s[64];
        look_week_range(y->cursor, rng, sizeof rng);
        rb->snprintf(s, sizeof s, "week %d: %s", y->cursor + 1, rng);
        look_text(look_font[LF_S15], 16, 202, s, bold ? p->ink : p->pink);
        long m = week_secs[y->cursor] / 60;
        int wt = week_tier(week_secs[y->cursor]);
        static const char * const nm[] = { NULL, "SUPERWEEK",
            "ULTRAWEEK ?!", "HYPERWEEK ?!?", "GIGAWEEK ?!?!", "OMEGAWEEK ?!?!?" };
        if (wt)
            rb->snprintf(s, sizeof s, "%ld min, %s", m, nm[wt]);
        else
            rb->snprintf(s, sizeof s, "%ld min", m);
        look_text(look_font[LF_S15], 16, 221, s,
                  wt ? (bold ? tier_col[wt] : look_dark(tier_col[wt], 170))
                     : (bold ? p->soft : blend565(p->bg, p->pink, 200)));
        return;
    }
    for (int i = 0; i < 2; i++) {
        int a2 = look_p(t, 900 + i * 120, 350);
        if (a2 <= 0)
            continue;
        char s[64];
        if (i == 0)
            rb->snprintf(s, sizeof s, "%d active weeks, SELECT to browse", y->active);
        else
            rb->snprintf(s, sizeof s, "longest daily streak: %d days", y->streak);
        int yy = 202 + i * 19;
        unsigned c = i == 0 ? (bold ? p->soft : p->pink)
                            : (bold ? blend565(bold_at(p, yy), p->soft, 190)
                                    : blend565(p->bg, p->pink, 200));
        look_text(look_font[LF_S15], 16, yy, s, look_fade(p, yy, c, a2));
    }
}

/* "Nov 9 to Nov 15" for a week of display_year (as week_range) */
static void look_week_range(int wi, char *out, size_t sz)
{
    int y1, m1, d1, y2, m2, d2;
    long s = display_day0 + (long)wi * 7, e = s + 6;
    long jan1 = days_from_civil(display_year, 1, 1);
    long last = days_from_civil(display_year + 1, 1, 1) - 1;
    if (s < jan1) s = jan1;
    if (e > last) e = last;
    civil_from_days(s, &y1, &m1, &d1);
    civil_from_days(e, &y2, &m2, &d2);
    rb->snprintf(out, sz, "%s %d to %s %d", month_abbr[m1], d1, month_abbr[m2], d2);
}

static void year_setup(struct year_page *y, const struct look_pal *p)
{
    bool rig = cheat_rigged();
    y->p = p;
    y->kick = rig ? "YOUR YEAR, ALLEGEDLY" : "YOUR YEAR SO FAR";
    y->kc = rig ? COL_CHEAT : 0;
    y->cursor = -1;
    long ylen = days_from_civil(display_year + 1, 1, 1)
              - days_from_civil(display_year, 1, 1);
    y->pct = (int)((long)year_elapsed_days() * 100 / ylen);
    y->active = 0;
    y->maxw = 0;
    for (int i = 0; i < n_weeks; i++) {
        if (week_secs[i] >= WEEK_ACTIVE_SECS) y->active++;
        if (week_secs[i] > y->maxw) y->maxw = week_secs[i];
    }
    y->streak = longest_streak();
    rb->snprintf(y->of, sizeof y->of, "of %d behind you", display_year);
}

static void year_base(const struct year_page *y)
{
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(y->p, CARD_YEAR, y->kick, y->kc ? y->kc : y->p->accent);
    else
        post_fill(y->p);
}

static int look_week_card(int wi, int dir);

/* SELECT on the year page: the same page with a frame on one week; SELECT
 * opens that week's recap (the wheel there flips weeks), MENU backs out */
static int look_week_browse(void)
{
    struct look_pal p;
    struct year_page y;
    look_pal_for(CARD_YEAR, &p);
    year_setup(&y, &p);
    int cursor = year_cur_week();
    if (cursor < 0) cursor = 0;
    bool still = false;
    for (;;) {
        if (!still) {
            year_base(&y);
            look_snap();
            still = true;
        }
        y.cursor = cursor;
        year_frame(&y, LOOK_END);
        rb->lcd_update();
        int btn = rb->button_get(true);
        if (btn == SYS_USB_CONNECTED)
            return btn;
        int base = btn & ~BUTTON_REPEAT;
        if (base == BUTTON_SCROLL_FWD || base == BUTTON_RIGHT) {
            if (cursor < n_weeks - 1) cursor++;
        } else if (base == BUTTON_SCROLL_BACK || base == BUTTON_LEFT) {
            if (cursor > 0) cursor--;
        } else if (base == BUTTON_SELECT && !(btn & BUTTON_REPEAT)) {
            int dir = 0;
            for (;;) {
                int b;
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
                rb->cpu_boost(true);   /* week_scan re-reads the log */
#endif
                b = look_week_card(cursor, dir);
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
                rb->cpu_boost(false);
#endif
                if (!b) b = rb->button_get(true);
                if (b == SYS_USB_CONNECTED)
                    return b;
                int bb = b & ~BUTTON_REPEAT;
                if ((bb == BUTTON_SCROLL_FWD || bb == BUTTON_RIGHT)
                        && cursor < n_weeks - 1) { cursor++; dir = +1; }
                else if ((bb == BUTTON_SCROLL_BACK || bb == BUTTON_LEFT)
                        && cursor > 0)           { cursor--; dir = -1; }
                else if (bb == BUTTON_PLAY)      { save_card(); dir = 0; }
                else if (bb == BUTTON_MENU || bb == BUTTON_SELECT)
                    break;
            }
            still = false;             /* the recap drew over everything */
        } else if (base == BUTTON_PLAY) {
            save_card();
        } else if (base == BUTTON_MENU) {
            return 0;
        }
    }
}

static int look_year(int idx, int dir)
{
    struct look_pal p;
    look_pal_for(idx, &p);
    bool rig = cheat_rigged();
    const char *kick = rig ? "YOUR YEAR, ALLEGEDLY" : "YOUR YEAR SO FAR";
    if (!display_year) {            /* all-time view with an unset clock */
        struct hero_page h;
        hero_init(&h, &p, kick);
        h.kc = rig ? COL_CHEAT : 0;
        h.fixed = "--";
        h.word = "no clock, no calendar";
        hero_line(&h, 0, "set the time & date to unlock this page");
        return hero_show(idx, dir, &h);
    }
    struct year_page y;
    year_setup(&y, &p);
    year_base(&y);
    return look_run(year_frame, &y, 1400, dir);
}

/* one week's recap: minutes, top artist and song, plays and skips */
static int look_week_card(int wi, int dir)
{
    struct look_pal p;
    struct hero_page h;
    struct week_info w;
    static char kick[48];
    static const char * const tag[] = { NULL, "SUPERWEEK", "ULTRAWEEK",
        "HYPERWEEK", "GIGAWEEK", "OMEGAWEEK" };
    look_pal_for(CARD_YEAR, &p);
    week_scan(wi, &w);
    int tier = week_tier(week_secs[wi]);
    if (tier)
        rb->snprintf(kick, sizeof kick, "WEEK %d   %s", wi + 1, tag[tier]);
    else
        rb->snprintf(kick, sizeof kick, "WEEK %d", wi + 1);
    hero_init(&h, &p, kick);
    if (tier)
        h.kc = spun_cfg.look == LOOK_BOLD ? tier_col[tier] : look_dark(tier_col[tier], 170);
    char rng[40];
    look_week_range(wi, rng, sizeof rng);
    if (w.plays == 0) {
        h.fixed = "0";
        h.word = "nothing logged this week";
        hero_line(&h, 0, "%s", rng);
        hero_line(&h, 0, "spin for other weeks, MENU: back");
    } else {
        h.num = w.mins;
        h.word = "minutes this week";
        hero_line(&h, 0, "%s", rng);
        hero_line(&h, spun_cfg.look == LOOK_BOLD ? p.ink : p.pink,
                  "top artist: %s", w.top_artist);
        hero_line(&h, spun_cfg.look == LOOK_BOLD ? p.ink : p.pink,
                  "top song: %s", w.top_track);
        hero_line(&h, 0, "%ld plays, %ld skips", w.plays, w.skips);
    }
    return hero_show(CARD_YEAR, dir, &h);
}

/* ---- every day of it: the year as a grid, lit in date order ---- */
struct heat_page {
    const struct look_pal *p;
    const char *kick;
    int active, elapsed;
    unsigned best;
    long best_day;
    char of[40], brightest[64];
};

static unsigned short heat_grid[N_WEEKS][7];

static void heat_frame(const void *v, long t)
{
    const struct heat_page *h = v;
    const struct look_pal *p = h->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 305, 255, 50, p->shape, t, 0);  /* clear of the lines */
        look_spaced(look_font[LF_B13], 16, 30, h->kick, 2, p->pink);
    }
    const int pitch = 5, cell = 4;
    int gx0 = (LCD_WIDTH - n_weeks * pitch + (pitch - cell)) / 2, gy0 = 46;
    long lit = (long)n_weeks * 7 * look_p(t, 100, 1100) / 256;
    for (int w = 0; w < n_weeks; w++) {
        for (int d = 0; d < 7; d++) {
            unsigned m = heat_grid[w][d];
            bool on = (long)(w * 7 + d) < lit;
            int y = gy0 + d * pitch;
            unsigned c = bold ? p->soft : p->pink;
            int a = 22;
            if (m && on) {
                c = bold ? p->accent : p->shape;
                a = (m < 15) ? 80 : (m < 60) ? 140 : (m < 180) ? 200 : 256;
                if (m >= 1440) {          /* all 1,440 minutes: crimson */
                    c = COL_FULL_DAY;
                    a = 256;
                }
            }
            look_rect(gx0 + w * pitch, y, cell, cell, c, a, 0, 0);
        }
    }
    const struct sfont *pf = &look_sf[look_font[LF_HERO70]];
    int nb = gy0 + 7 * pitch + 8 + pf->ascent;             /* number baseline */
    char s[16];
    commafmt(look_ease(h->active, t - 100, 1100), s, sizeof s);
    if (bold)
        look_text(look_font[LF_HERO70], 14, nb, s, p->ink);
    else
        look_roll(look_font[LF_HERO70], 12, nb, s, t, p->pink);
    int a = look_p(t, 700, 400);
    look_text(look_font[LF_B20], 16, nb + 24, h->of,
              look_fade(p, nb + 18, bold ? p->ink : p->word, a));
    if (h->best) {
        int a2 = look_p(t, 1000, 350);
        look_text(look_font[LF_S15], 16, nb + 46, h->brightest,
                  look_fade(p, nb + 40, bold ? p->soft : p->pink, a2));
    }
}

static int look_heat(int idx, int dir)
{
    struct look_pal p;
    look_pal_for(idx, &p);
    if (!display_year) {
        struct hero_page h;
        hero_init(&h, &p, "EVERY DAY OF IT");
        h.fixed = "--";
        h.word = "no clock, no calendar";
        hero_line(&h, 0, "set the time & date to unlock this page");
        return hero_show(idx, dir, &h);
    }
    struct heat_page h;
    h.p = &p;
    h.kick = "EVERY DAY OF IT";
    rb->memset(heat_grid, 0, sizeof heat_grid);
    h.active = 0;
    h.best = 0;
    h.best_day = 0;
    for (int i = 0; i < day_n; i++) {
        long rel = days[i].day - display_day0;
        if (rel < 0 || rel >= 7L * n_weeks)
            continue;
        unsigned m = day_shown_secs(&days[i]) / 60;
        if (m > 0xFFFF) m = 0xFFFF;
        heat_grid[rel / 7][rel % 7] = (unsigned short)m;
        h.active++;
        if (m > h.best) { h.best = m; h.best_day = days[i].day; }
    }
    h.elapsed = year_elapsed_days();
    rb->snprintf(h.of, sizeof h.of, "of %d days had music", h.elapsed);
    h.brightest[0] = '\0';
    if (h.best) {
        int by, bm, bd;
        civil_from_days(h.best_day, &by, &bm, &bd);
        rb->snprintf(h.brightest, sizeof h.brightest,
                     "best day: %uh %02um on %s %d",
                     h.best / 60, h.best % 60, month_abbr[bm], bd);
    }
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, h.kick, p.accent);
    else
        post_fill(&p);
    return look_run(heat_frame, &h, 1400, dir);
}

/* ---- listening type: four sliders, then the name ---- */
static const struct {
    const char *lo, *hi;
    char lc, hc;
    int mid;
} look_axis[4] = {
    { "roamer",   "devotee",   'R', 'D', TYPE_MID_DEVOTEE },
    { "explorer", "repeater",  'E', 'F', TYPE_MID_REPEATER },
    { "sampler",  "committed", 'S', 'C', TYPE_MID_COMMITTED },
    { "daylight", "night owl", 'L', 'N', TYPE_MID_NIGHT },
};
static const char * const look_type_name[16] = {
    "The Free Spirit",       "The Night Scout",
    "The Adventurer",        "The Midnight Wanderer",
    "The Channel Hopper",    "The Midnight Zapper",
    "The Comfort Curator",   "The Night Ritualist",
    "The Catalog Sifter",    "The Night Miner",
    "The Completionist",     "The Deep Diver",
    "The Picky Superfan",    "The Restless Fan",
    "The True Believer",     "The Midnight Devotee",
};

struct type_page {
    const struct look_pal *p;
    const char *kick;
    int val[4], pos[4], tt;
    bool rig;
    char code[12];
};

static void type_frame(const void *v, long t)
{
    const struct type_page *y = v;
    const struct look_pal *p = y->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 305, -5, 50, p->shape, t, 0);   /* clear of the name */
        look_spaced(look_font[LF_B13], 16, 30, y->kick, 2, p->pink);
    }
    const int TX0 = 112, TX1 = 208, ROWY = 64, ROWH = 28;
    for (int i = 0; i < 4; i++) {
        int yr = ROWY + i * ROWH;
        bool hi = y->val[i] >= look_axis[i].mid;
        unsigned on = bold ? p->ink : p->pink;
        unsigned off = bold ? blend565(bold_at(p, yr), p->soft, 120)
                            : blend565(p->bg, p->pink, 110);
        look_text(look_font[LF_S15], 16, yr + 5, look_axis[i].lo, hi ? off : on);
        int w = look_width(look_font[LF_S15], look_axis[i].hi);
        look_text(look_font[LF_S15], LCD_WIDTH - 16 - w, yr + 5, look_axis[i].hi,
                  hi ? on : off);
        look_rect(TX0, yr - 1, TX1 - TX0, 3, bold ? p->soft : p->pink, 70, 1, 1);
        look_rect((TX0 + TX1) / 2, yr - 5, 1, 11, bold ? p->soft : p->pink, 110, 0, 0);
        int cur = 50 + (int)look_ease(y->pos[i] - 50, t - 100 - i * 80, 800);
        int mx = TX0 + (TX1 - TX0) * cur / 100;
        look_disc(mx, yr, 6, bold ? p->peak : p->shape, 256);
    }
    int a = look_p(t, 1100, 400);
    if (a > 0) {
        look_spaced(look_font[LF_B13], 16, 188, y->code, 3,
                    look_fade(p, 182, bold ? p->accent : p->word, a));
        const char *name = y->rig ? "The Fraud" : look_type_name[y->tt];
        unsigned c = y->rig ? COL_CHEAT : (bold ? p->ink : p->pink);
        int f = look_font[LF_HEAD29];
        if (look_width(f, name) > LCD_WIDTH - 32)
            f = look_font[LF_B20];
        look_text(f, 16, 220, name, look_fade(p, 210, c, a));
    }
}

static int look_type(int idx, int dir)
{
    struct look_pal p;
    struct type_page y;
    look_pal_for(idx, &p);
    y.p = &p;
    y.kick = "YOUR LISTENING TYPE";
    y.rig = cheat_rigged();
    type_axes(y.val);                  /* the same four as the Classic page */
    y.tt = 0;
    int n = 0;
    for (int i = 0; i < 4; i++) {
        bool hi = y.val[i] >= look_axis[i].mid;
        if (hi) y.tt |= 8 >> i;
        y.code[n++] = hi ? look_axis[i].hc : look_axis[i].lc;
        if (i < 3) y.code[n++] = ' ';
        y.pos[i] = (y.val[i] <= look_axis[i].mid)
                 ? y.val[i] * 50 / look_axis[i].mid
                 : 50 + (y.val[i] - look_axis[i].mid) * 50 / (100 - look_axis[i].mid);
    }
    y.code[n] = '\0';
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, y.kick, p.accent);
    else
        post_fill(&p);
    return look_run(type_frame, &y, 1600, dir);
}

/* ---- that's a wrap ---- */
struct outro_page {
    const struct look_pal *p;
    const char *kick;
    long mins, plays, next;
    int songs;
    bool rig;
    char artist[64];
};

static int outro_stat(int f, int x, int base, const char *num, const char *lab,
                      unsigned cn, unsigned cl)
{
    x += look_text(f, x, base, num, cn) + 6;
    return x + look_text(look_font[LF_S15], x, base, lab, cl) + 18;
}

static void outro_frame(const void *v, long t)
{
    const struct outro_page *o = v;
    const struct look_pal *p = o->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 290, 14, 84, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, o->kick, 2, p->pink);
        if (!export_mode) {
            int w = look_width(look_font[LF_B13], "settings  >");
            look_text(look_font[LF_B13], LCD_WIDTH - 16 - w, 30, "settings  >", p->pink);
        }
    }
    unsigned cn = bold ? p->ink : p->word, cl = bold ? p->soft : p->pink;
    char a[16], b[16], c[16];
    commafmt(look_ease(o->mins, t - 100, 900), a, sizeof a);
    commafmt(look_ease(o->plays, t - 250, 900), b, sizeof b);
    commafmt(look_ease(o->songs, t - 400, 900), c, sizeof c);
    int f = look_font[LF_HEAD29];
    outro_stat(f, 16, 78, a, "minutes", cn, cl);
    int x = outro_stat(f, 16, 114, b, "plays", cn, cl);
    outro_stat(f, x, 114, c, "songs", cn, cl);

    int a1 = look_p(t, 700, 350);
    if (o->artist[0] && a1 > 0) {
        look_text(look_font[LF_B13], 16, 140, "#1 ARTIST", look_fade(p, 134, cl, a1));
        char fb[64];
        look_fit(look_font[LF_B20], o->artist, LCD_WIDTH - 32, fb, sizeof fb);
        look_text(look_font[LF_B20], 16, 162, fb, look_fade(p, 156, cn, a1));
    }
    int a2 = look_p(t, 900, 350);
    if (a2 > 0) {
        if (o->next) {
            char nb[16], s[48];
            commafmt(o->next, nb, sizeof nb);
            rb->snprintf(s, sizeof s, "next badge: %s minutes", nb);
            look_text(look_font[LF_S15], 16, 190, s, look_fade(p, 184, cl, a2));
            int w = LCD_WIDTH - 32;
            look_rect(16, 198, w, 5, bold ? p->soft : p->pink, 50, 2, 2);
            int fill = (int)((long)w * o->mins / o->next) * look_p(t, 1000, 600) / 256;
            if (fill >= 5)
                look_rect(16, 198, fill, 5, bold ? p->peak : p->shape, 256, 2, 2);
        } else {
            look_text(look_font[LF_S15], 16, 196, "100,000+ minutes. you broke the scale.",
                      look_fade(p, 190, COL_GOLD, a2));
        }
    }
    int a3 = look_p(t, 1200, 350);
    if (a3 > 0) {
        const char *s = o->rig ? "play it straight next year" : "see you next time";
        look_text(look_font[LF_S15], 16, 228, s,
                  look_fade(p, 222, o->rig ? COL_CHEAT : cl, a3));
    }
}

static int look_outro(int idx, int dir)
{
    struct look_pal p;
    struct outro_page o;
    struct agg *a[1];
    static const long stones[] = { 1000, 2500, 5000, 10000, 25000, 50000, 100000 };
    look_pal_for(idx, &p);
    rb->memset(&o, 0, sizeof o);
    o.p = &p;
    o.kick = "THAT'S A WRAP";
    o.mins = total_seconds / 60;
    o.plays = total_plays;
    o.songs = unique_tracks;
    o.rig = cheat_rigged();
    if (top_n(&t_artist, a, 1, TOP_PLAYS) == 1)
        rb->strlcpy(o.artist, agg_name(a[0]), sizeof o.artist);
    for (unsigned i = 0; i < sizeof stones / sizeof stones[0]; i++)
        if (o.mins < stones[i]) { o.next = stones[i]; break; }
    if (spun_cfg.look == LOOK_BOLD) {
        bold_base(&p, idx, o.kick, p.accent);
        if (!export_mode) {
            int w = look_width(look_font[LF_B13], "settings  >");
            look_text(look_font[LF_B13], LCD_WIDTH - 16 - w, 32, "settings  >", p.soft);
        }
    } else {
        post_fill(&p);
    }
    return look_run(outro_frame, &o, 1600, dir);
}

/* ---- the simple hero pages ---- */
static int look_simple(int idx, int dir)
{
    struct look_pal p;
    struct hero_page h;
    struct agg *na[1];
    look_pal_for(idx, &p);
    switch (idx) {
    case CARD_INTRO: {
        bool rig = cheat_rigged();
        static char yr[8];
        hero_init(&h, &p, "MY YEAR IN MUSIC");
        h.intro = true;
        yr[0] = '\0';
        if (ts_max) {
            int y, m, d;
            civil_from_days(ts_max / 86400, &y, &m, &d);
            rb->snprintf(yr, sizeof yr, "%d", y);
        }
        h.fixed = yr;
        h.word = rig ? "Your Year, Rigged" : "Your Year, Spun";
        h.wc = rig ? COL_CHEAT : 0;
        if (ts_min) {
            int y1, m1, d1, y2, m2, d2;
            civil_from_days(ts_min / 86400, &y1, &m1, &d1);
            civil_from_days(ts_max / 86400, &y2, &m2, &d2);
            if (y1 != y2)
                hero_line(&h, 0, "%s %d %d to %s %d %d", month_abbr[m1], d1, y1,
                          month_abbr[m2], d2, y2);
            else
                hero_line(&h, 0, "%s %d to %s %d %d", month_abbr[m1], d1,
                          month_abbr[m2], d2, y2);
        }
        hero_line(&h, spun_cfg.look == LOOK_BOLD ? p.accent : p.word, "spin to begin  >");
        break;
    }
    case CARD_PLAYS:
        hero_init(&h, &p, "TRACKS PLAYED");
        h.num = total_plays;
        h.word = "plays";
        hero_line(&h, 0, "%d different songs", unique_tracks);
        hero_line(&h, 0, "every one of them, a choice");
        break;
    case CARD_NIGHT: {
        long night = 0;
        for (int i = 0; i < 5; i++) night += hour_hist[i];
        hero_init(&h, &p, "THE 3AM CLUB");
        h.num = night;
        h.word = "night plays";
        if (!night) {
            hero_line(&h, 0, "Your nights are quiet. Respect.");
            break;
        }
        hero_line(&h, 0, "between midnight and 5am");
        if (top_n(&t_artist, na, 1, TOP_NIGHT) == 1)
            hero_line(&h, 0, "usually %s", agg_name(na[0]));
        if (top_n(&t_track, na, 1, TOP_NIGHT) == 1)
            hero_line(&h, 0, "on repeat: %s", agg_name(na[0]));
        break;
    }
    case CARD_SKIPS: {
        long total = total_plays + total_skips;
        hero_init(&h, &p, "THE SKIP REPORT");
        h.num = total ? (int)((total_skips * 100) / total) : 0;
        h.suffix = "%";
        h.word = "of plays were skips";
        if (top_n(&t_track, na, 1, TOP_SKIPS) == 1) {
            hero_line(&h, 0, "most skipped");
            hero_line(&h, spun_cfg.look == LOOK_BOLD ? p.ink : p.pink, "%s", agg_name(na[0]));
        }
        break;
    }
    default:
        return -1;
    }
    return hero_show(idx, dir, &h);
}

/* the achievements page (called from achievements_core.h, which owns the
 * counts); false = draw Classic */
static bool look_ach(int idx, int dir, int done, int total, int newn,
                     long finish, bool rig, int *ret)
{
    if (spun_cfg.look == LOOK_CLASSIC || !look_fonts_ok((1u << LF_N) - 1))
        return false;
    struct look_pal p;
    struct hero_page h;
    look_pal_for(idx, &p);
    const char *kick = rig ? "YOU KNOW WHAT YOU DID"
                     : done >= total - 1 ? "CERTIFIED 100% ORGANIC" : "ACHIEVEMENTS";
    hero_init(&h, &p, kick);
    h.kc = rig ? COL_CHEAT : done >= total - 1 ? COL_ICE : 0;
    h.num = done;
    h.nc = rig ? COL_CHEAT : 0;
    static char of[32];
    rb->snprintf(of, sizeof of, "of %d badges earned", total);
    h.word = of;
    if (newn > 0)
        hero_line(&h, spun_cfg.look == LOOK_BOLD ? COL_GOLD_HI
                                                 : look_dark(COL_GOLD, 150),
                  "%d NEW, press SELECT", newn);
    else
        hero_line(&h, 0, "press SELECT to browse");
    if (!rig && finish > 0)
        hero_line(&h, 0, "on track to finish in the year %ld", finish);
    else if (!rig && finish < 0)
        hero_line(&h, 0, "the wall is complete. go outside.");
    *ret = hero_show(idx, dir, &h);
    return true;
}

/* the page in the active look; false = draw Classic */
/* ---- the optional spotlight pages: Bold / Poster ---- */
struct spot_page {
    const struct look_pal *p;
    struct spot s;
    bool song;
    const char *kick;
};

static void spot_frame(const void *v, long t)
{
    const struct spot_page *S = v;
    const struct look_pal *p = S->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 300, 4, 92, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, S->kick, 2, p->pink);
    }
    unsigned ink = bold ? p->ink : p->pink, soft = bold ? p->soft : p->word;
    unsigned acc = bold ? p->accent : p->word;
    if (!S->s.top) {
        int a = look_p(t, 100, 300);
        look_text(look_font[LF_B20], 16, 112, "No plays logged yet",
                  look_fade(p, 106, ink, a));
        return;
    }
    int x = 16, top = 48;
    if (S->s.bm) {
        if (look_p(t, 0, 250) >= 128) {
            rb->lcd_set_drawmode(DRMODE_SOLID);
            rb->lcd_bitmap(S->s.bm, 16 + (BIG_PX - S->s.bw) / 2,
                           top + (BIG_PX - S->s.bh) / 2, S->s.bw, S->s.bh);
        }
        x = 16 + BIG_PX + 12;
    }
    int w = LCD_WIDTH - 16 - x;
    char f[64], b[48], n1[16];
    int a1 = look_p(t, 150, 350), a2 = look_p(t, 300, 350);
    int fn = look_font[LF_HEAD29];
    if (look_width(fn, agg_name(S->s.top)) > w)
        fn = look_font[LF_B20];
    look_fit(fn, agg_name(S->s.top), w, f, sizeof f);
    int y = top + 26;
    look_text(fn, x, y, f, look_fade(p, y - 10, ink, a1));
    y += 22;
    if (S->song && S->s.by) {
        look_fit(look_font[LF_S15], agg_name(S->s.by), w, f, sizeof f);
        look_text(look_font[LF_S15], x, y, f, look_fade(p, y - 8, acc, a1));
        y += 22;
    }
    commafmt(S->s.top->count, n1, sizeof n1);
    rb->snprintf(b, sizeof b, "%s plays", n1);
    look_text(look_font[LF_B20], x, y, b, look_fade(p, y - 10, ink, a2));
    y += 20;
    rb->snprintf(b, sizeof b, "%d%% of all plays", S->s.share);
    look_text(look_font[LF_S15], x, y, b, look_fade(p, y - 8, soft, a2));
    y += 18;
    spot_hours(S->s.top->seconds, b, sizeof b);
    look_text(look_font[LF_S15], x, y, b, look_fade(p, y - 8, soft, a2));
    for (int i = 0; i < S->s.nsongs; i++) {
        int yy = top + BIG_PX + 30 + i * 20;
        int a = look_p(t, 500 + i * 90, 300);
        if (a <= 0)
            continue;
        commafmt(S->s.songs[i]->count, n1, sizeof n1);
        int vx = LCD_WIDTH - 16 - look_width(look_font[LF_B13], n1);
        rb->snprintf(b, sizeof b, "%d", i + 1);
        look_text(look_font[LF_B13], 16, yy, b, look_fade(p, yy - 8, acc, a));
        look_fit(look_font[LF_S15], agg_name(S->s.songs[i]), vx - 10 - 34, f, sizeof f);
        look_text(look_font[LF_S15], 34, yy, f, look_fade(p, yy - 8, ink, a));
        look_text(look_font[LF_B13], vx, yy, n1, look_fade(p, yy - 8, soft, a * 3 / 4));
    }
}

static int look_spot(int idx, int dir)
{
    struct look_pal p;
    static struct spot_page S;
    look_pal_for(idx, &p);
    S.p = &p;
    S.song = idx == CARD_TOPSONG;
    S.kick = S.song ? "YOUR TOP SONG" : "YOUR TOP ARTIST";
    spot_data(S.song, &S.s, themes[idx].accent);
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, S.kick, p.accent);
    else
        post_fill(&p);
    return look_run(spot_frame, &S, 900 + 3 * 90, dir);
}

/* ---- year vs year: Bold / Poster ---- */
struct cmp_page {
    const struct look_pal *p;
    char kick[32];
};

static void cmp_rtext(int f, int xr, int y, const char *s, unsigned c)
{
    look_text(f, xr - look_width(f, s), y, s, c);
}

static void cmp_frame(const void *v, long t)
{
    const struct cmp_page *C = v;
    const struct look_pal *p = C->p;
    bool bold = spun_cfg.look == LOOK_BOLD;
    look_restore(0, 0, LCD_WIDTH, LCD_HEIGHT);
    if (!bold) {
        post_disc(p, 305, -5, 50, p->shape, t, 0);
        look_spaced(look_font[LF_B13], 16, 30, C->kick, 2, p->pink);
    }
    unsigned ink = bold ? p->ink : p->pink, soft = bold ? p->soft : p->word;
    unsigned acc = bold ? p->accent : p->word;
    const struct ystat *a = cmp_prev, *b = cmp_cur;
    char v1[16], v2[16], pc[16], f[64];
    int fb13 = look_font[LF_B13], fb20 = look_font[LF_B20], fs15 = look_font[LF_S15];
    int a0 = look_p(t, 0, 300);
    rb->snprintf(v1, sizeof v1, "%d", a->year);
    rb->snprintf(v2, sizeof v2, "%d", b->year);
    cmp_rtext(fb13, 182, 58, v1, look_fade(p, 50, soft, a0));
    cmp_rtext(fb13, 256, 58, v2, look_fade(p, 50, soft, a0));
    static const char *lab[3] = { "MINUTES", "PLAYS", "SONGS" };
    long va[3] = { a->secs / 60, a->plays, a->songs };
    long vb[3] = { b->secs / 60, b->plays, b->songs };
    int rows = cmp_slots ? 3 : 2;           /* no tables: no song counts */
    for (int i = 0; i < rows; i++) {
        int y = 82 + i * 24;
        int al = look_p(t, 100 + i * 90, 300);
        if (al <= 0)
            continue;
        look_spaced(fb13, 16, y, lab[i], 1, look_fade(p, y - 8, acc, al));
        commafmt(va[i], v1, sizeof v1);
        commafmt(vb[i], v2, sizeof v2);
        if (i == 2) {
            cmp_plus(a, v1, sizeof v1);
            cmp_plus(b, v2, sizeof v2);
        }
        cmp_rtext(fs15, 182, y, v1, look_fade(p, y - 8, ink, al));
        cmp_rtext(fb20, 256, y, v2, look_fade(p, y - 8, ink, al));
        cmp_pct(va[i], vb[i], pc, sizeof pc);
        cmp_rtext(fb13, LCD_WIDTH - 16, y, pc, look_fade(p, y - 8, soft, al));
    }
    static const char *nlab[2] = { "TOP ARTIST", "TOP SONG" };
    const char *na[2] = { a->best_art, a->best_song };
    const char *nb[2] = { b->best_art, b->best_song };
    for (int i = 0; cmp_slots && i < 2; i++) {
        int y = 164 + i * 38;
        int al = look_p(t, 400 + i * 90, 300);
        if (al <= 0)
            continue;
        look_spaced(fb13, 16, y, nlab[i], 1, look_fade(p, y - 8, acc, al));
        rb->snprintf(v1, sizeof v1, "%d", a->year);
        look_text(fb13, 16, y + 18, v1, look_fade(p, y + 10, soft, al));
        look_fit(fs15, na[i], 104, f, sizeof f);
        look_text(fs15, 52, y + 18, f, look_fade(p, y + 10, ink, al));
        rb->snprintf(v2, sizeof v2, "%d", b->year);
        look_text(fb13, 164, y + 18, v2, look_fade(p, y + 10, soft, al));
        look_fit(fs15, nb[i], 104, f, sizeof f);
        look_text(fs15, 200, y + 18, f, look_fade(p, y + 10, ink, al));
    }
}

static int look_compare(int idx, int dir)
{
    struct look_pal p;
    static struct cmp_page C;
    cmp_compute(themes[idx].accent);
    look_pal_for(idx, &p);
    C.p = &p;
    rb->snprintf(C.kick, sizeof C.kick, "%d VS %d", cmp_cur->year, cmp_prev->year);
    if (spun_cfg.look == LOOK_BOLD)
        bold_base(&p, idx, C.kick, p.accent);
    else
        post_fill(&p);
    return look_run(cmp_frame, &C, 700 + 2 * 90, dir);
}

static bool look_page_draw(int idx, int dir, int *ret)
{
    switch (idx) {
    case CARD_MINUTES:
        *ret = spun_cfg.look == LOOK_BOLD ? bold_minutes(idx, dir)
                                          : poster_minutes(idx, dir);
        return true;
    case CARD_TOPARTIST:
    case CARD_TOPSONG:
        *ret = look_spot(idx, dir);
        return true;
    case CARD_COMPARE:
        *ret = look_compare(idx, dir);
        return true;
    case CARD_ARTISTS:
        *ret = look_list_page(idx, dir, &t_artist, TOP_PLAYS, "TOP ARTISTS",
                              "No plays logged yet", false);
        return true;
    case CARD_SONGS:
        *ret = look_list_page(idx, dir, &t_track, TOP_PLAYS, "TOP SONGS",
                              "No plays logged yet", false);
        return true;
    case CARD_ALBUMS:
        *ret = look_list_page(idx, dir, &t_album, TOP_PLAYS, "TOP ALBUMS",
                              "No plays logged yet", true);
        return true;
    case CARD_LOYAL:
        *ret = look_list_page(idx, dir, &t_track, TOP_LOYAL, "NEVER SKIPPED",
                              "You skip everything?!", false);
        return true;
    case CARD_REDIS:
        *ret = look_list_page(idx, dir, &t_track, TOP_REDIS, "REMEMBER THESE?",
                              "No forgotten favourites yet", false);
        return true;
    case CARD_CLOCK:
        *ret = look_clock(idx, dir);
        return true;
    case CARD_YEAR:
        *ret = look_year(idx, dir);
        return true;
    case CARD_HEAT:
        *ret = look_heat(idx, dir);
        return true;
    case CARD_TYPE:
        *ret = look_type(idx, dir);
        return true;
    case CARD_OUTRO:
        *ret = look_outro(idx, dir);
        return true;
    case CARD_INTRO: case CARD_PLAYS: case CARD_NIGHT: case CARD_SKIPS:
        *ret = look_simple(idx, dir);
        return true;
    default:
        return false;
    }
}

/* one frame of the morph at k (0..256): old content (weight wa) and new
 * still layer (weight wb) as differences from their own backgrounds, over
 * a background between the two */
/* colours travel by hue (HSV), not through grey: purple -> blue -> green */
static int morph_hsv(const int c[3], int *s, int *v)
{
    int mx = c[0], mn = c[0];
    for (int i = 1; i < 3; i++) {
        if (c[i] > mx) mx = c[i];
        if (c[i] < mn) mn = c[i];
    }
    int d = mx - mn;
    *v = mx;
    *s = mx ? d * 255 / mx : 0;
    if (!d)
        return -1;                                   /* grey: no hue */
    int h;
    if (mx == c[0])      h = (c[1] - c[2]) * 256 / d;
    else if (mx == c[1]) h = 512 + (c[2] - c[0]) * 256 / d;
    else                 h = 1024 + (c[0] - c[1]) * 256 / d;
    return h < 0 ? h + 1536 : h;                     /* 0..1535 */
}

static void morph_rgb(int h, int s, int v, int o[3])
{
    if (h < 0 || s <= 0) { o[0] = o[1] = o[2] = v; return; }
    int f = h & 255, p = v * (255 - s) / 255;
    int q = v * (255 * 256 - s * f) / (255 * 256);
    int t = v * (255 * 256 - s * (256 - f)) / (255 * 256);
    switch (h >> 8) {
    case 0:  o[0] = v; o[1] = t; o[2] = p; break;
    case 1:  o[0] = q; o[1] = v; o[2] = p; break;
    case 2:  o[0] = p; o[1] = v; o[2] = t; break;
    case 3:  o[0] = p; o[1] = q; o[2] = v; break;
    case 4:  o[0] = t; o[1] = p; o[2] = v; break;
    default: o[0] = v; o[1] = p; o[2] = q; break;
    }
}

/* the short way round from a's hue to b's (0 when either is grey) */
static int morph_dh(const int a[3], const int b[3])
{
    int s, v;
    int ha = morph_hsv(a, &s, &v), hb = morph_hsv(b, &s, &v);
    if (ha < 0 || hb < 0)
        return 0;
    int dh = hb - ha;
    if (dh > 768) dh -= 1536;
    if (dh < -768) dh += 1536;
    return dh;
}

static void morph_mix(const int a[3], const int b[3], int e, int dir, int o[3])
{
    if (e <= 0)   { o[0] = a[0]; o[1] = a[1]; o[2] = a[2]; return; }
    if (e >= 256) { o[0] = b[0]; o[1] = b[1]; o[2] = b[2]; return; }
    int sa, va, sb, vb;
    int ha = morph_hsv(a, &sa, &va), hb = morph_hsv(b, &sb, &vb);
    if (ha < 0 && hb < 0) {
        for (int c = 0; c < 3; c++)
            o[c] = a[c] + (b[c] - a[c]) * e / 256;
        return;
    }
    if (ha < 0) ha = hb;
    if (hb < 0) hb = ha;
    int dh = hb - ha;                                /* the short way round */
    if (dh > 768) dh -= 1536;
    if (dh < -768) dh += 1536;
    if (dir > 0 && dh < 0) dh += 1536;               /* this way round, as asked */
    if (dir < 0 && dh > 0) dh -= 1536;
    int h = ha + dh * e / 256;
    if (h < 0) h += 1536;
    if (h >= 1536) h -= 1536;
    morph_rgb(h, sa + (sb - sa) * e / 256, va + (vb - va) * e / 256, o);
}

static int morph_span(int cx, int cy, int r, int y, int *x0, int *x1)
{
    int dy = y - cy;
    if (r <= 0 || dy < -r || dy > r)
        return 0;
    int hw = look_isqrt((unsigned long)(r * r - dy * dy));
    *x0 = cx - hw;
    *x1 = cx + hw;
    return 1;
}

#if LCD_PIXELFORMAT != RGB565
static bool look_morph(void) { return false; }   /* the tables assume RGB565 */
#else
/* The per-pixel work is three table lookups: for one (background, target)
 * colour pair and a weight w, a channel becomes target + w * (source -
 * background), clamped, checkerboard-dithered and already RGB565. The
 * source is the old frame (first half) or the new still layer (second
 * half); in the middle only the target colours show. */
struct morph_lut {
    uint16_t r[2][32], g[2][64], b[2][32];
    int m[3], mk[3], w, ok;
};

static void morph_chan(uint16_t *t0, uint16_t *t1, int bits, int shift,
                       int m, int mk, int w)
{
    int top = (1 << bits) - 1, n = 1 << bits;
    for (int i = 0; i < n; i++) {
        int s8 = bits == 6 ? (i << 2) | (i >> 4) : (i << 3) | (i >> 2);
        int v = mk + ((w * (s8 - m)) >> 8);
        v = v < 0 ? 0 : v > 255 ? 255 : v;
        int q0 = ((v * top + 63) * 257) >> 16, q1 = ((v * top + 191) * 257) >> 16;
        t0[i] = (uint16_t)((q0 > top ? top : q0) << shift);
        t1[i] = (uint16_t)((q1 > top ? top : q1) << shift);
    }
}

static void morph_lut_set(struct morph_lut *L, const int m[3], const int mk[3], int w)
{
    bool all = !L->ok || L->w != w;
    if (all || L->m[0] != m[0] || L->mk[0] != mk[0])
        morph_chan(L->r[0], L->r[1], 5, 11, m[0], mk[0], w);
    if (all || L->m[1] != m[1] || L->mk[1] != mk[1])
        morph_chan(L->g[0], L->g[1], 6, 5, m[1], mk[1], w);
    if (all || L->m[2] != m[2] || L->mk[2] != mk[2])
        morph_chan(L->b[0], L->b[1], 5, 0, m[2], mk[2], w);
    for (int c = 0; c < 3; c++) {
        L->m[c] = m[c];
        L->mk[c] = mk[c];
    }
    L->w = w;
    L->ok = 1;
}

static void morph_run(fb_data *dst, const fb_data *src, int x0, int x1, int y,
                      const struct morph_lut *L)
{
    int p = (x0 ^ y) & 1;
    const uint16_t *r0 = L->r[p], *g0 = L->g[p], *b0 = L->b[p];
    const uint16_t *r1 = L->r[p ^ 1], *g1 = L->g[p ^ 1], *b1 = L->b[p ^ 1];
    int x = x0;
    for (; x < x1; x += 2) {
        unsigned s = src[x];
        dst[x] = r0[s >> 11] | g0[(s >> 5) & 63] | b0[s & 31];
        s = src[x + 1];
        dst[x + 1] = r1[s >> 11] | g1[(s >> 5) & 63] | b1[s & 31];
    }
    if (x == x1) {
        unsigned s = src[x];
        dst[x] = r0[s >> 11] | g0[(s >> 5) & 63] | b0[s & 31];
    }
}

static int morph_cx(int x)
{
    return x < 0 ? 0 : x > LCD_WIDTH ? LCD_WIDTH : x;
}

static void morph_frame(fb_data *fb, ptrdiff_t st, int k)
{
    const struct morph_desc *A = &morph_prev, *B = &morph_cur;
    if (k >= 256) {                          /* exactly the new page's start */
        for (int y = 0; y < LCD_HEIGHT; y++)
            rb->memcpy(fb + y * st, &look_bg[y * LCD_WIDTH], LCD_WIDTH * sizeof(fb_data));
        if (B->kind == 2)
            for (int i = 0; i < B->nd; i++)
                look_disc(B->d[i].cx, B->d[i].cy, B->d[i].r, B->d[i].c, 256);
        return;
    }
    int e = (k * k * (768 - 2 * k)) >> 16;          /* smoothstep, 0..256 */
    int wa = 256 - k * 256 / 115;                    /* old text: gone at 0.45 */
    int wb = (k - 141) * 256 / 115;                  /* new: from 0.55 on */
    if (wa < 0) wa = 0;
    if (wb < 0) wb = 0;
    if (wb > 256) wb = 256;
    bool olda = wa > 0;
    int w = olda ? wa : wb;
    const struct morph_desc *S = olda ? A : B;       /* the source's own page */
    const fb_data *sbuf = olda ? look_prev : look_bg;
    /* Poster: the discs on their way, paired by drawing order */
    int nd = A->nd > B->nd ? A->nd : B->nd;
    int dcx[MORPH_DISCS], dcy[MORPH_DISCS], dr[MORPH_DISCS];
    int dc[MORPH_DISCS][3];
    for (int i = 0; i < nd; i++) {
        int ha = i < A->nd, hb = i < B->nd;
        int ax = ha ? A->d[i].cx : B->d[i].cx, ay = ha ? A->d[i].cy : B->d[i].cy;
        int bx = hb ? B->d[i].cx : ax, by = hb ? B->d[i].cy : ay;
        int ar = ha ? A->d[i].r : 0, br = hb ? B->d[i].r : 0;
        int ac[3], bc[3];
        look_rgb3(ha ? A->d[i].c : B->d[i].c, ac);
        look_rgb3(hb ? B->d[i].c : A->d[i].c, bc);
        dcx[i] = ax + (bx - ax) * e / 256;
        dcy[i] = ay + (by - ay) * e / 256;
        dr[i] = ar + (br - ar) * e / 256;
        morph_mix(ac, bc, e, 0, dc[i]);
    }
    int pa[3], pb[3], sbg[3];
    look_rgb3(A->bg, pa);
    look_rgb3(B->bg, pb);
    look_rgb3(S->bg, sbg);
    int k0[3], k1[3];                                /* the background ends now */
    if (A->kind == 1) {
        /* both ends of the gradient turn the same way round the colour
         * wheel, or the top and bottom pass through different hues */
        int d0 = morph_dh(A->g0, B->g0), d1 = morph_dh(A->g1, B->g1);
        int dir = (d0 > 0) == (d1 > 0) ? 0 : (d0 + d1 > 0 ? 1 : -1);
        morph_mix(A->g0, B->g0, e, dir, k0);
        morph_mix(A->g1, B->g1, e, dir, k1);
    } else {
        morph_mix(pa, pb, e, 0, k0);
        k1[0] = k0[0]; k1[1] = k0[1]; k1[2] = k0[2];
    }
    /* the source's own discs: only the old frame has any (a new still
     * layer is drawn before its discs) */
    int snd = (olda && S->kind == 2) ? S->nd : 0;
    int sm[MORPH_DISCS][3];
    for (int i = 0; i < snd; i++)
        look_rgb3(S->d[i].c, sm[i]);
    static struct morph_lut lut[1 + MORPH_DISCS][1 + MORPH_DISCS];
    for (int i = 0; i <= MORPH_DISCS; i++)
        for (int j = 0; j <= MORPH_DISCS; j++)
            lut[i][j].ok = 0;
    for (int y = 0; y < LCD_HEIGHT; y++) {
        int gm[3], gk[3];
        for (int c = 0; c < 3; c++) {
            gk[c] = k0[c] + (k1[c] - k0[c]) * y / (LCD_HEIGHT - 1);
            gm[c] = A->kind == 1
                  ? S->g0[c] + (S->g1[c] - S->g0[c]) * y / (LCD_HEIGHT - 1)
                  : sbg[c];
        }
        fb_data *row = fb + y * st;
        const fb_data *src = sbuf + y * LCD_WIDTH;
        if (A->kind == 1) {
            morph_lut_set(&lut[0][0], gm, gk, w);
            morph_run(row, src, 0, LCD_WIDTH - 1, y, &lut[0][0]);
            continue;
        }
        /* Poster: cut the row where a disc starts or ends */
        int cut[2 + 4 * MORPH_DISCS], nc = 0;
        int mx0[MORPH_DISCS], mx1[MORPH_DISCS], min[MORPH_DISCS];
        int kx0[MORPH_DISCS], kx1[MORPH_DISCS], kin[MORPH_DISCS];
        cut[nc++] = 0;
        cut[nc++] = LCD_WIDTH;
        for (int i = 0; i < MORPH_DISCS; i++) {
            min[i] = i < snd && morph_span(S->d[i].cx, S->d[i].cy, S->d[i].r, y,
                                           &mx0[i], &mx1[i]);
            kin[i] = i < nd && morph_span(dcx[i], dcy[i], dr[i], y, &kx0[i], &kx1[i]);
            if (min[i]) {
                cut[nc++] = morph_cx(mx0[i]);
                cut[nc++] = morph_cx(mx1[i] + 1);
            }
            if (kin[i]) {
                cut[nc++] = morph_cx(kx0[i]);
                cut[nc++] = morph_cx(kx1[i] + 1);
            }
        }
        for (int i = 1; i < nc; i++) {               /* at most 10: insertion */
            int v = cut[i], j = i - 1;
            while (j >= 0 && cut[j] > v) {
                cut[j + 1] = cut[j];
                j--;
            }
            cut[j + 1] = v;
        }
        for (int s = 0; s + 1 < nc; s++) {
            int a = cut[s], b = cut[s + 1];
            if (b <= a)
                continue;
            int mid = (a + b - 1) / 2, im = 0, ik = 0;
            for (int i = 0; i < MORPH_DISCS; i++) {
                if (min[i] && mid >= mx0[i] && mid <= mx1[i]) im = i + 1;
                if (kin[i] && mid >= kx0[i] && mid <= kx1[i]) ik = i + 1;
            }
            morph_lut_set(&lut[im][ik], im ? sm[im - 1] : gm, ik ? dc[ik - 1] : gk, w);
            morph_run(row, src, a, b - 1, y, &lut[im][ik]);
        }
    }
}

/* present_card's turn on a page change: run the morph instead of the wipe */
static bool look_morph(void)
{
    if (!morph_pending)
        return false;
    morph_pending = false;
    if (!morph_prev.kind || morph_prev.kind != morph_cur.kind)
        return false;
    ptrdiff_t st;
    fb_data *fb = look_fb(&st);
    if (!fb)
        return false;
    int frames = 0;
    long start = *rb->current_tick;
    for (;;) {
        long t = (*rb->current_tick - start) * 1000 / HZ;
        int k = t >= MORPH_MS ? 256 : (int)(t * 256 / MORPH_MS);
        morph_frame(fb, st, k);
        rb->lcd_update();
        frames++;
        if (k >= 256)
            break;
        rb->yield();
    }
#ifdef MORPH_FPS_LOG
    {
        long ms = (*rb->current_tick - start) * 1000 / HZ;
        int fd = rb->open(ROCKBOX_DIR "/spun_morph.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (fd >= 0) {
            rb->fdprintf(fd, "%d frames in %ld ms\n", frames, ms);
            rb->close(fd);
        }
    }
#endif
    morph_disc_full = (morph_cur.kind == 2);   /* the discs are in place */
    return true;
}
#endif /* RGB565 */

/* the deck's entry: Bold / Poster draw the page if they can. On a page
 * change the old frame and its record are kept for the morph. */
static bool look_page(int idx, int dir, int *ret)
{
    if (spun_cfg.look == LOOK_CLASSIC || !look_fonts_ok((1u << LF_N) - 1)) {
        morph_cur.kind = 0;
        return false;
    }
    morph_pending = false;
    if (dir != 0 && !export_mode && morph_cur.kind
        && spun_cfg.transition == 0) {           /* Transitions: Smooth */
        ptrdiff_t st;
        fb_data *fb = look_fb(&st);
        if (fb) {
            for (int y = 0; y < LCD_HEIGHT; y++)
                rb->memcpy(&look_prev[y * LCD_WIDTH], fb + y * st,
                           LCD_WIDTH * sizeof(fb_data));
            morph_prev = morph_cur;
            morph_pending = true;
        }
    }
    morph_disc_full = false;
    morph_cur.kind = 0;
    morph_cur.nd = 0;
    bool ok = look_page_draw(idx, dir, ret);
    morph_pending = false;
    morph_disc_full = false;
    if (!ok)
        morph_cur.kind = 0;
    return ok;
}

#endif /* SPUN_LOOKS */
#if defined(WRAPPED_WITH_LOOKS) && !defined(SPUN_LOOKS)
static bool look_morph(void) { return false; }   /* no looks on this target */
#endif
#endif /* SPUN_LOOK_H */
