/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Siebe Majoor
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, without warranty of any
 * kind, either express or implied.
 *
 ****************************************************************************/

/* ============================================================
 *  Spun: parse the core playback log (or a .scrobbler.log when one
 *  holds data) and present Spotify-style stat cards on the device
 *
 *  Shared between wrapped.c (the standalone plugin) and stats.c
 *  (the Apple-style menu). Include after plugin.h; entry point is
 *  wrapped_show().
 * ============================================================ */

#ifndef WRAPPED_CORE_H
#define WRAPPED_CORE_H

#ifndef SCREEN_W
#define SCREEN_W  LCD_WIDTH
#define SCREEN_H  LCD_HEIGHT
#endif

#define LOG_PATH       "/.scrobbler.log"
#define PLAYBACK_LOG_PATH "/.rockbox/playback.log"
#define PLAYBACK_LOG_STEM "/.rockbox/playback"   /* rotated: playback_0001.log ... */
#define NAME_MAX_LEN   40
static bool wrapped_quiet;      /* set by the watcher: nothing on screen (see load_msg) */

/* ---- cheat detection ----
 * The core logger signs everything it writes to the playback family
 * (playback_sig.h); the parser below re-hashes the raw bytes as they
 * stream through lrd_buf and compares. History edited on a PC comes up
 * "rigged", and once rigged, always rigged: the verdict is remembered in
 * wrapped_cheat.dat. (Wiping logs + sig + the wrapped .dat files together
 * is a clean factory reset, not a cheat.) */
#include "playback_sig.h"

static unsigned cheat_flags;           /* persistent bits, mirror of the file */
static bool     cheat_flags_loaded;
static int      cheat_live = -1;       /* this crunch: -1 no verdict, 0 clean,
                                          1 rigged */

#define COL_CHEAT     LCD_RGBPACK( 90,225,105)
#define COL_CHEAT_HI  LCD_RGBPACK(200,255,210)
#define COL_FULL_DAY  LCD_RGBPACK(220, 20, 60)   /* crimson: all 1,440 minutes */

/* reject bogus timestamps from a never-set RTC (those land in the year 2000) */
#define MIN_VALID_TS   1104537600UL    /* 2005-01-01 00:00 UTC */

/* 0 = all-time; otherwise restrict Wrapped to this single calendar year */
static int filter_year = 0;

/* year-progress card: listened seconds per calendar (Mon-Sun) week of the
 * displayed year. Weeks anchor to the Monday on or before Jan 1, so the
 * first/last segments can be partial; a year touches at most 54 of them. */
#define N_WEEKS          54          /* array bound; n_weeks = real count */
#define WEEK_ACTIVE_SECS (30*60)     /* a week turns green at 30+ minutes */
#define SUPER_WEEK_SECS  (1440*60)   /* 24h+ in one week = gold "superweek" */
#define ULTRA_WEEK_SECS  (2880*60)   /* 48h+ = diamond "ultraweek" (touch grass) */
#define HYPER_WEEK_SECS  (4320*60)   /* 72h+ = violet "hyperweek" */
#define GIGA_WEEK_SECS   (5760*60)   /* 96h+ = ember "gigaweek" */
#define OMEGA_WEEK_SECS  (7200*60)   /* 120h+ = white-hot "omegaweek" */

/* week-bar geometry, shared by the year card and the week browser */
#define WB_PITCH 5
#define WB_SEGW  4
#define WB_H     12
#define WB_Y     160
#define WB_X     ((SCREEN_W - (n_weeks * WB_PITCH - (WB_PITCH - WB_SEGW))) / 2)
#define COL_GOLD      LCD_RGBPACK(255,185, 50)
#define COL_GOLD_HI   LCD_RGBPACK(255,240,170)
#define COL_ICE       LCD_RGBPACK(120,220,255)
#define COL_ICE_HI    LCD_RGBPACK(235,252,255)
#define COL_VIO       LCD_RGBPACK(200,135,255)
#define COL_VIO_HI    LCD_RGBPACK(240,225,255)
#define COL_EMBER     LCD_RGBPACK(255,120, 85)
#define COL_EMBER_HI  LCD_RGBPACK(255,220,195)
#define COL_OMEGA     LCD_RGBPACK(255,255,255)
#define COL_OMEGA_HI  LCD_RGBPACK(190,245,255)
#define COL_PINK      LCD_RGBPACK(255,145,205)
#define COL_PINK_HI   LCD_RGBPACK(255,222,240)

/* week tiers: 0 = quiet .. 5 = omegaweek. The bar pill, week-card kicker/
 * tagline and week-browser footer all key off the same ladder; thresholds
 * match the AM_WEEK_MINS badges in ach_table.h (1440/2880/4320/5760/7200) */
static const unsigned tier_secs[] = { 0, SUPER_WEEK_SECS, ULTRA_WEEK_SECS,
                                      HYPER_WEEK_SECS, GIGA_WEEK_SECS,
                                      OMEGA_WEEK_SECS };
static const unsigned tier_col[]  = { 0, COL_GOLD, COL_ICE, COL_VIO,
                                      COL_EMBER, COL_OMEGA };
static const unsigned tier_hi[]   = { 0, COL_GOLD_HI, COL_ICE_HI, COL_VIO_HI,
                                      COL_EMBER_HI, COL_OMEGA_HI };
static int week_tier(unsigned secs)
{
    int t = 5;
    while (t > 0 && secs < tier_secs[t]) t--;
    return t;
}
static unsigned week_secs[N_WEEKS];
static int  n_weeks = 52;            /* Mon-aligned weeks touching the year */
static int  display_year;            /* year the progress card describes */
static long display_day0;            /* unix-day of the Monday on/before its
                                        Jan 1 (bogus sentinel if no year) */

/* forward decls (defined lower, but the log parsers below need them) */
static void civil_from_days(long z, int *y, int *m, int *d);
static long days_from_civil(int y, int m, int d);
static int  year_of_ts(unsigned long ts);

/* How many list items one wheel event should move. The clickwheel driver
 * posts at most ONE scroll event at a time (only when the button queue is
 * empty) and encodes the wheel velocity in the event data; stock lists turn
 * that into a step count with button_apply_acceleration(), which is not in
 * the plugin API, so this replicates it for the ipod6g tuning
 * (WHEEL_ACCEL_START=270, WHEEL_ACCELERATION=3). */
static inline int wheel_steps(void)
{
#ifdef HAVE_BUTTON_DATA
    unsigned data = (unsigned)rb->button_get_data();
    int delta = (data >> 24) & 0x7f;
    if (data & (1u << 31)) {
        unsigned v = data & 0xffffffu;
        v = ((65536u / 270u) * v) >> (16 - 4);   /* 28.4 fixed point */
        v = (v*v*v*v + (1u << 15)) >> 16;
        if (v > 1)
            delta *= v;
    }
    return delta > 0 ? delta : 1;
#else
    return 1;
#endif
}

/* Optional per-entry tap for the achievements plugin: achievements.c
 * defines ACH_HOOK before including this header and receives every entry
 * the parsers actually count (browse-taps excluded), AFTER the aggregate
 * tables were updated for it. No-op otherwise. */
#ifndef ACH_HOOK
#define ACH_HOOK(ts, valid_ts, listened, secs, artist, title) do { } while (0)
#endif
/* every line's listening time, played or not (badge day/week tallies and
 * the music-in-every-minute check). No-op otherwise. */
#ifndef ACH_TIME
#define ACH_TIME(ts, valid_ts, secs, played) do { } while (0)
#endif

/* ---- the lists: songs, artists, albums (2026-12-02) ----
 * One dense, append-only array for all three kinds, found through an index
 * of slots. An entry is 32 bytes and holds no name: it is known by a 40-bit
 * hash of its name (its first 39 bytes, as ever) and remembers where in the
 * log a line that names it starts, so the few names a page shows are read
 * back from the log when they are needed (agg_name). The three kinds share
 * whatever memory the player has (it used to be three fixed tables of
 * 68-byte entries: 4,000 songs on a 6th gen, 2,000 on a Video). */
enum { K_TRACK, K_ARTIST, K_ALBUM, K_N };
#define LOC_NONE 0xFFFFFFFFu

struct agg {
    uint32_t       h;        /* name hash, salted by kind (with h2: the key) */
    uint32_t       loc;      /* where a line that names it starts in the log;
                                songs: their latest listened play (its file) */
    unsigned       seconds;  /* listened time */
    int            count;    /* listened plays (rating L) */
    int            night;    /* plays between midnight and 5am */
    uint32_t       last_ts;  /* songs: most recent listened play (0 = unknown) */
    int            owner1;   /* songs: artist entry + 1 (0 = unknown) */
    uint16_t       skips;    /* rating S occurrences (stops at 65,535) */
    uint8_t        h2;       /* 8 more bits of the name hash */
    uint8_t        kind;     /* K_* */
};

/* ranking modes for top_n() */
enum top_mode {
    TOP_PLAYS,      /* most listened plays */
    TOP_SKIPS,      /* most skipped */
    TOP_LOYAL,      /* most plays among never-skipped */
    TOP_REDIS,      /* most plays among not heard since redis_cutoff */
    TOP_NIGHT,      /* most plays between midnight and 5am */
};
static unsigned long redis_cutoff;   /* set after parsing, from ts_max */

struct daycount {
    long     day;    /* unix-day index = ts / 86400 */
    int      count;
    unsigned secs;   /* listened seconds that day (heatmap fuel) */
    unsigned char full;  /* music in every one of its 1,440 minutes */
};

/* one kind's view of the list */
struct htable {
    int kind;
    int n;           /* its entries (Year vs year's extra ones not counted) */
};

/* aggregate results */
static struct htable t_track = { K_TRACK, 0 }, t_artist = { K_ARTIST, 0 },
                     t_album = { K_ALBUM, 0 };
static struct agg *ag_items;         /* every entry, in the order first seen */
static int         ag_n, ag_cap;
static void       *ag_slots;         /* item index + 1; 16 bits while they fit */
static unsigned    ag_nslots;
static bool        ag_wide;
static uint32_t    ag_loc = LOC_NONE;  /* where the line being counted starts */
static unsigned    crunch_gen;       /* bumped by every log crunch (what was
                                        read back from the log belongs to one) */
static struct daycount *days;
static int    day_cap, day_n;
static int    hour_hist[24];

static long   total_plays;     /* L */
static long   total_skips;     /* S */
static long   total_seconds;   /* sum of L lengths */
static long   ts_min, ts_max;
static int    unique_tracks;   /* distinct titles with >=1 listened play */

/* every entry of one kind, in the order first seen */
#define AG_EACH(a, k) \
    for (struct agg *a = ag_items; a < ag_items + ag_n; a++) \
        if (a->kind == (k))

/* bump allocator over the plugin buffer */
static char  *abuf;
static size_t abuf_sz, abuf_used;

static void *aalloc(size_t n)
{
    n = (n + 3u) & ~3u;
    if (abuf_used + n > abuf_sz)
        return NULL;
    void *p = abuf + abuf_used;
    abuf_used += n;
    rb->memset(p, 0, n);
    return p;
}

static int next_pow2(int v)
{
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}

static unsigned hash_str(const char *s)
{
    unsigned h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
}

/* what one entry costs: itself, its index slots, and the two counters Year
 * vs year borrows per entry when its page is shown */
#define AG_SLOTS(cap)  ((unsigned)(cap) + (unsigned)(cap) / 4 + 16)
#define AG_BYTES(cap)  ((size_t)(cap) * sizeof(struct agg) \
                        + (size_t)AG_SLOTS(cap) * ((cap) > 65534 ? 4 : 2))
#define AG_YVY_BYTES(cap) ((size_t)(cap) * 4)

/* (re)start the list with room for cap entries of any kind */
static bool ag_init(int cap)
{
    ag_n = 0;
    t_track.n = t_artist.n = t_album.n = 0;
    ag_wide = cap > 65534;
    ag_nslots = AG_SLOTS(cap);
    ag_items = aalloc((size_t)cap * sizeof(struct agg));
    ag_slots = aalloc((size_t)ag_nslots * (ag_wide ? 4 : 2));
    ag_cap = (ag_items && ag_slots) ? cap : 0;
    return ag_cap > 0;
}

/* the key of a name: FNV-1a over its first 39 bytes (what used to be stored
 * and compared) plus 8 bits of a second hash; salted by kind */
static uint32_t ag_key(int kind, const char *name, uint8_t *h2)
{
    uint32_t h = 2166136261u, g = 5381u;
    for (int i = 0; i < NAME_MAX_LEN - 1 && name[i]; i++) {
        unsigned char c = (unsigned char)name[i];
        h = (h ^ c) * 16777619u;
        g = g * 33u + c;
    }
    *h2 = (uint8_t)(g ^ (g >> 8) ^ (g >> 16));
    return h + (uint32_t)kind * 0x9E3779B9u;
}

/* mode 0: find only. 1: find or add. 2: find or add without counting it in
 * its kind (Year vs year, for songs only last year had) */
static struct agg *ag_lookup(struct htable *t, const char *name, int mode)
{
    if (!ag_cap)
        return NULL;
    uint8_t h2;
    uint32_t h = ag_key(t->kind, name, &h2);
    unsigned i = (unsigned)(((uint64_t)h * ag_nslots) >> 32);
    for (;;) {
        unsigned s = ag_wide ? ((uint32_t *)ag_slots)[i] : ((uint16_t *)ag_slots)[i];
        if (!s)
            break;
        struct agg *a = &ag_items[s - 1];
        if (a->h == h && a->h2 == h2 && a->kind == t->kind)
            return a;
        if (++i == ag_nslots)
            i = 0;
    }
    if (!mode || ag_n >= ag_cap)
        return NULL;
    struct agg *a = &ag_items[ag_n++];
    rb->memset(a, 0, sizeof *a);
    a->h = h;
    a->h2 = h2;
    a->kind = (uint8_t)t->kind;
    a->loc = ag_loc;
    if (ag_wide)
        ((uint32_t *)ag_slots)[i] = (uint32_t)ag_n;
    else
        ((uint16_t *)ag_slots)[i] = (uint16_t)ag_n;
    if (mode == 1)
        t->n++;
    return a;
}

/* find existing only: never mints an entry */
static struct agg * __attribute__((unused)) htable_find(struct htable *t, const char *name)
{
    return ag_lookup(t, name, 0);
}

/* find existing or create; returns NULL only if the list is full */
static struct agg *htable_get(struct htable *t, const char *name)
{
    return ag_lookup(t, name, 1);
}

/* one more skip of a song */
static inline void ag_skip(struct agg *a)
{
    if (a->skips < 0xFFFF)
        a->skips++;
}

static void day_add(long day, unsigned secs)
{
    /* logs are roughly chronological, so check the tail first */
    if (day_n && days[day_n - 1].day == day) {
        days[day_n - 1].count++;
        days[day_n - 1].secs += secs;
        return;
    }
    for (int i = 0; i < day_n; i++) {
        if (days[i].day == day) {
            days[i].count++;
            days[i].secs += secs;
            return;
        }
    }
    if (day_n < day_cap) {
        days[day_n].day = day;
        days[day_n].count = 1;
        days[day_n].secs = secs;
        days[day_n].full = 0;
        day_n++;
    }
}

static unsigned long parse_ul(const char *s)
{
    unsigned long v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return v;
}

/* split a tab-separated line in place; fills up to maxf field pointers */
static int split_tabs(char *line, char **f, int maxf)
{
    int n = 0;
    f[n++] = line;
    while (*line && n < maxf) {
        if (*line == '\t') {
            *line = '\0';
            f[n++] = line + 1;
        }
        line++;
    }
    return n;
}

/* ---- buffered line reader ----
 * rb->read_line() fetches 32 bytes at a time and lseek()s backwards after
 * every line to "put back" what it over-read - thousands of read+seek calls
 * per pass, which is what made opening Wrapped crawl once the log grew.
 * This streams the file through one 4 KB buffer instead: sequential reads,
 * no seeking. One log is read at a time, so a single shared instance is fine. */
static struct {
    int  fd;
    int  pos, len;
    int  next;   /* playback-family chain: >0 = numbered log to try next,
                    0 = live log is next, -1 = single file / chain done */
} lrd = { .fd = -1, .next = -1 };
/* 16 KB: the 5G-class targets pay dearly per read call, and the family
 * can be half a megabyte - fewer, fatter reads (costs static RAM, fine) */
static char lrd_buf[16384];

/* raw-byte hash of a full family pass, accumulated at the refill point
 * below; only playback_parse turns it on (probes stop early) */
static bool     lrd_hash_on;
static uint64_t lrd_hash;
static uint64_t lrd_hash_n;

/* where things are in the log: lrd_base = bytes of this pass before lrd_buf,
 * lrd_line_off = where the line lrd_line last returned starts. The crunch
 * also notes where each file of the family ends (fam_*), so any line can be
 * read back later from its offset alone (line_at). */
static uint32_t lrd_base, lrd_line_off;
#define FAM_MAX 256
static uint32_t fam_end[FAM_MAX];    /* bytes up to the end of file k */
static uint16_t fam_no[FAM_MAX];     /* its number; 0 = the live log */
static int      fam_n;
static bool     fam_rec;             /* this pass notes the family (the crunch) */
static bool     fam_scrob;           /* the noted family is the scrobbler log */
static int      lrd_no;              /* the open file's number */
static bool     lrd_noted;           /* its end is in fam_end already */

static bool lrd_open(const char *path)
{
    lrd.fd   = rb->open(path, O_RDONLY);
    lrd.pos  = lrd.len = 0;
    lrd.next = -1;
    lrd_base = 0;
    lrd_no = 0;
    lrd_noted = false;
    return lrd.fd >= 0;
}

static void lrd_close(void)
{
    if (lrd.fd >= 0) rb->close(lrd.fd);
    lrd.fd = -1;
    lrd.next = -1;
}

/* open the next file of the rotated playback-log family */
static bool lrd_advance(void)
{
    if (lrd.fd >= 0) rb->close(lrd.fd);
    lrd.fd  = -1;
    lrd.pos = lrd.len = 0;
    while (lrd.next > 0) {
        char p[48];
        rb->snprintf(p, sizeof p, "%s_%04d.log", PLAYBACK_LOG_STEM, lrd.next);
        lrd_no = lrd.next;
        lrd_noted = false;
        lrd.next++;
        lrd.fd = rb->open(p, O_RDONLY);
        if (lrd.fd >= 0)
            return true;
        lrd.next = 0;          /* first missing number ends the numbered run */
    }
    if (lrd.next == 0) {
        lrd.next = -1;         /* the live log is the final link */
        lrd_no = 0;
        lrd_noted = false;
        lrd.fd = rb->open(PLAYBACK_LOG_PATH, O_RDONLY);
    }
    return lrd.fd >= 0;
}

/* The core rotates an oversized playback.log (511 KB cap) to the next free
 * playback_NNNN.log at boot, so history accumulates across a whole family
 * of files. Read them all: numbered logs oldest-first, live log last. */
static bool lrd_open_playback(void)
{
    lrd.pos = lrd.len = 0;
    lrd.next = 1;
    lrd_base = 0;
    return lrd_advance();
}

/* next line into line[] (CR/LF stripped, NUL-terminated; an over-long line
 * is truncated but consumed whole, so its tail can't masquerade as the next
 * line). Steps across the playback family transparently, treating each
 * file's end as a line break. Returns false only when everything is read. */
static bool lrd_line(char *line, int sz)
{
    int n = 0;
    bool started = false;
    for (;;) {
        if (lrd.pos >= lrd.len) {
            lrd_base += (uint32_t)lrd.len;
            lrd.len = (lrd.fd >= 0) ? rb->read(lrd.fd, lrd_buf, sizeof(lrd_buf)) : 0;
            if (lrd_hash_on && lrd.len > 0) {
                lrd_hash = pbl_hash_step(lrd_hash, lrd_buf, lrd.len);
                lrd_hash_n += lrd.len;
            }
            lrd.pos = 0;
            if (lrd.len <= 0) {
                lrd.len = 0;
                if (fam_rec && lrd.fd >= 0 && !lrd_noted && fam_n < FAM_MAX) {
                    fam_end[fam_n] = lrd_base;        /* this file ends here */
                    fam_no[fam_n++] = (uint16_t)lrd_no;
                    lrd_noted = true;
                }
                if (n > 0)
                    break;                    /* flush an unterminated tail */
                if (lrd.next >= 0 && lrd_advance())
                    continue;                 /* next file in the family */
                break;
            }
        }
        if (!started) {
            lrd_line_off = lrd_base + (uint32_t)lrd.pos;
            started = true;
        }
        char c = lrd_buf[lrd.pos++];
        if (c == '\n') { line[n] = '\0'; return true; }
        if (c != '\r' && n < sz - 1) line[n++] = c;
    }
    line[n] = '\0';
    return n > 0;   /* final line without a trailing newline still counts */
}

/* which log feeds the stats. Decided ONCE per run (see wrapped_show) so the
 * year pre-scan, the main parse and the week drill-down can never disagree:
 * a freshly-created .scrobbler.log holding only '#' header lines used to
 * shadow a playback.log full of history and splash "Log is empty". */
static bool src_scrob;

/* 0 = no data lines, 1 = has data (reader must already be open) */
static int lrd_probe_data(void)
{
    char line[640];
    int r = 0;
    while (lrd_line(line, sizeof(line))) {
        if (line[0] != '#' && line[0] != '\0') { r = 1; break; }
    }
    lrd_close();
    return r;
}

/* -1 = file missing, 0 = exists but no data lines, 1 = has data */
static int log_probe(const char *path)
{
    if (!lrd_open(path))
        return -1;
    return lrd_probe_data();
}

static int log_probe_playback(void)
{
    if (!lrd_open_playback())
        return -1;
    return lrd_probe_data();
}

/* ---- cheat verdict machinery ---- */

static bool sig_read(struct pbl_sig *s)
{
    int fd = rb->open(PBL_SIG_PATH, O_RDONLY);
    if (fd < 0)
        return false;
    bool ok = (rb->read(fd, s, sizeof(*s)) == sizeof(*s)
               && s->magic == PBL_SIG_MAGIC);
    rb->close(fd);
    return ok;
}

static void cheat_flags_save(void)
{
    int fd = rb->open(CHEAT_DAT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    unsigned long magic = CHEAT_DAT_MAGIC;
    rb->write(fd, &magic, 4);
    rb->write(fd, &cheat_flags, 4);
    rb->close(fd);
}

static void cheat_flags_load(void)
{
    if (cheat_flags_loaded)
        return;
    cheat_flags_loaded = true;
    cheat_flags = 0;
    int fd = rb->open(CHEAT_DAT_PATH, O_RDONLY);
    if (fd >= 0) {
        unsigned long magic = 0;
        unsigned f = 0;
        if (rb->read(fd, &magic, 4) == 4 && magic == CHEAT_DAT_MAGIC
            && rb->read(fd, &f, 4) == 4)
            cheat_flags = f;
        rb->close(fd);
    }
    /* Spun 2.0: v1.x could convict on a bad read (a shared buffer in the
     * FAT driver, fixed in this build's core), and a verdict never expires.
     * Every device gets one fresh look: the guilty bit is dropped once and
     * the next crunch judges again - a log that really changed is back to
     * rigged within seconds, a clean one stays clean. */
    if (!(cheat_flags & CHEAT_F_RECHECKED)) {
        bool was = (cheat_flags & CHEAT_F_CHEATED) != 0;
        cheat_flags = (cheat_flags & ~CHEAT_F_CHEATED) | CHEAT_F_RECHECKED;
        if (was)
            cheat_flags_save();
    }
}

static void cheat_mark(unsigned f)
{
    if ((cheat_flags & f) == f)
        return;
    cheat_flags |= f;
    cheat_flags_save();
}

/* the one question everything else asks */
static bool cheat_rigged(void)
{
    return (cheat_flags & CHEAT_F_CHEATED) || cheat_live == 1;
}

/* fresh stats-free re-hash of the on-disk family, re-opening every file.
 * Only used to double-check a guilty verdict, so it may clobber lrd and
 * lrd_hash state. false = not even the live log would open. */
static bool family_rehash(uint64_t *h, uint64_t *n)
{
    char line[640];
    if (!lrd_open_playback())
        return false;
    lrd_hash = PBL_HASH_BASIS;
    lrd_hash_n = 0;
    lrd_hash_on = true;
    while (lrd_line(line, sizeof(line)))
        ;
    lrd_hash_on = false;
    lrd_close();
    *h = lrd_hash;
    *n = lrd_hash_n;
    return true;
}

/* verdict for a playback-family crunch: sig_pre was read before the parse,
 * lrd_hash/lrd_hash_n cover every raw byte the parse consumed.
 *
 * Guilt never latches from a single look: the achwatch rebase fires the
 * instant USB unplugs and can race the remount, and to a one-shot verifier
 * a transiently unopenable playback_0001.log is indistinguishable from a
 * truncation cheat (2026-08-03: a phone unplug convicted a clean log that
 * way). A guilty look is re-tried on fresh reads with a pause for the
 * storage to settle; only guilt that survives every look sticks. The taint
 * flag is exempt - it lives inside the sig itself, so no re-read can
 * excuse it. Real cheats just spend a few extra seconds being sure. */
#define CHEAT_LOOKS 6                     /* first look + 5 settled retries */
static bool cheat_healed;   /* verdict went guilty->innocent on a retry: the
                             * parse raced the disk, its aggregates are just
                             * as suspect (wrapped_reload crunches again) */
static bool ach_reset_ran __attribute__((unused));  /* "start over" wiped the disk out from under
                             * whatever UI is currently open: fold gently */

/* Why a guilty verdict latched, one line per new latch, so the next
 * "rigged" can be told apart from a disk fault: a read race gives a
 * different wrong hash on every look, a damaged sector the same one. */
#define CHEAT_REASON_PATH "/.rockbox/spun_verdict.log"
static void cheat_reason(const char *why, const struct pbl_sig *sig,
                         bool sig_ok, const uint64_t *lh,
                         const uint64_t *ln, int looks)
{
    int fd = rb->open(CHEAT_REASON_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    struct tm *tm = rb->get_time();
    rb->fdprintf(fd, "%04d-%02d-%02d %02d:%02d:%02d %s",
                 tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                 tm->tm_hour, tm->tm_min, tm->tm_sec, why);
    if (sig_ok)
        rb->fdprintf(fd, " sig n=%lu h=%08lx%08lx f=%lu",
                     (unsigned long)sig->nbytes,
                     (unsigned long)(sig->hash >> 32),
                     (unsigned long)(uint32_t)sig->hash, (unsigned long)sig->flags);
    else
        rb->fdprintf(fd, " sig none");
    for (int i = 0; i < looks; i++)
        rb->fdprintf(fd, " | n=%lu h=%08lx%08lx", (unsigned long)ln[i],
                     (unsigned long)(lh[i] >> 32), (unsigned long)(uint32_t)lh[i]);
    rb->fdprintf(fd, "\n");
    rb->close(fd);
}

static void cheat_judge(const struct pbl_sig *sig_pre, bool sig_pre_ok)
{
    struct pbl_sig sig;
    bool     sig_ok = sig_pre_ok;
    uint64_t h = lrd_hash, n = lrd_hash_n;
    uint64_t look_h[CHEAT_LOOKS], look_n[CHEAT_LOOKS];

    cheat_flags_load();
    cheat_healed = false;
    bool was_cheated = (cheat_flags & CHEAT_F_CHEATED) != 0;
    /* a pending "start over": the disk is mid-reset on purpose; the core
     * consumes the flag and re-blesses at the next boot */
    if (rb->file_exists(SPUN_RESET_FLAG)) {
        cheat_live = -1;
        return;
    }
    if (sig_ok)
        sig = *sig_pre;

    for (int look = 1; ; look++) {
        look_h[look - 1] = h;
        look_n[look - 1] = n;
        if (sig_ok) {
            cheat_mark(CHEAT_F_SIG_SEEN);
            if (sig.flags & PBL_SIG_TAINTED) {
                cheat_live = 1;
                if (!was_cheated)
                    cheat_reason("tainted", &sig, true, look_h, look_n, look);
                cheat_mark(CHEAT_F_CHEATED);
                return;
            }
            if (n == sig.nbytes && h == sig.hash) {
                cheat_live = 0;
                cheat_healed = (look > 1);
                return;
            }
        } else if (!(cheat_flags & CHEAT_F_SIG_SEEN)) {
            /* no sig and none ever seen: an old core build never signed */
            cheat_live = -1;
            return;
        }
        if (look == CHEAT_LOOKS)
            break;
        rb->sleep(HZ);
        sig_ok = sig_read(&sig);
        if (!family_rehash(&h, &n)) {
            h = 0;             /* family unreadable: guilty for this look, */
            n = 0;             /* keep watching                            */
        }
    }

    /* guilt survived every look. One excuse left: the core flushing tracks
     * moved the log and the sig under us the whole time - churn, no verdict */
    if (sig_pre_ok && sig_ok
        && (sig.nbytes != sig_pre->nbytes || sig.hash != sig_pre->hash)) {
        cheat_live = -1;
        return;
    }
    cheat_live = 1;
    if (!was_cheated)
        cheat_reason("mismatch", &sig, sig_ok, look_h, look_n, CHEAT_LOOKS);
    cheat_mark(CHEAT_F_CHEATED);
}

/* verdict for a scrobbler-sourced crunch: a device that signs its playback
 * log sourcing stats from an unsigned .scrobbler.log is the obvious side
 * door, so it counts. A device that never signed stays unverifiable. */
static void cheat_judge_scrob(void)
{
    cheat_flags_load();
    cheat_healed = false;
    if (rb->file_exists(SPUN_RESET_FLAG)) {
        cheat_live = -1;
        return;
    }
    struct pbl_sig s;
    bool s_ok = sig_read(&s);
    if (s_ok || (cheat_flags & CHEAT_F_SIG_SEEN)) {
        cheat_live = 1;
        if (!(cheat_flags & CHEAT_F_CHEATED))
            cheat_reason("scrobbler", &s, s_ok, NULL, NULL, 0);
        cheat_mark(CHEAT_F_CHEATED);
    } else {
        cheat_live = -1;
    }
}

/* shared per-play timestamp bookkeeping: date span, clock, days, weeks */
static void tally_time(unsigned long ts, unsigned secs)
{
    if (!ts_min || (long)ts < ts_min) ts_min = ts;
    if ((long)ts > ts_max) ts_max = ts;
    hour_hist[(ts % 86400UL) / 3600UL]++;
    day_add(ts / 86400UL, secs);

    long rel = (long)(ts / 86400UL) - display_day0;
    if (rel >= 0 && rel < 7L * N_WEEKS) {
        int wi = (int)(rel / 7);
        if (wi >= n_weeks) wi = n_weeks - 1;
        week_secs[wi] += secs;
    }
}

/* ---- listening time = clock time while music plays (2026-11-29) ----
 * The log's elapsed stops ~0.4 s short of a song's real end and whole
 * seconds dropped the rest, so a nonstop day could never add up to one.
 * A song that starts within TM_B2B_MS of the previous line's end gets
 * the clock time between the two lines; otherwise its own elapsed.
 * Milliseconds carry from line to line. Runs over every line in log
 * order (filtered or not), so the chain never skips one. */
#define TM_B2B_MS 3000L
static unsigned long tm_prev_ts;   /* end stamp of the previous line */
static unsigned      tm_carry_ms;

static void __attribute__((unused)) tm_reset(void)
{
    tm_prev_ts = 0;
    tm_carry_ms = 0;
}

static unsigned __attribute__((unused)) tm_credit(unsigned long ts, bool valid_ts,
                                                   unsigned long el_ms)
{
    unsigned long ms = el_ms;
    if (valid_ts && tm_prev_ts && ts >= tm_prev_ts
        && ts - tm_prev_ts <= el_ms / 1000UL + TM_B2B_MS / 1000 + 1) {
        long gap = (long)((ts - tm_prev_ts) * 1000UL) - (long)el_ms;
        if (gap >= -TM_B2B_MS && gap <= TM_B2B_MS)
            ms = (ts - tm_prev_ts) * 1000UL;
    }
    tm_prev_ts = valid_ts ? ts : 0;
    ms += tm_carry_ms;
    tm_carry_ms = (unsigned)(ms % 1000UL);
    return (unsigned)(ms / 1000UL);
}

/* time of a line that is not a play: the totals, the day and week it
 * ended in, and its song/artist/album only where they already exist (a
 * skip or tap must never mint an artist, an album or an active day) */
static void __attribute__((unused)) tm_add_unplayed(unsigned long ts, bool valid_ts,
        unsigned secs, const char *artist, const char *title, const char *album_key)
{
    if (!secs)
        return;
    total_seconds += secs;
    struct agg *a;
    if ((a = htable_find(&t_artist, artist)))   a->seconds += secs;
    if ((a = htable_find(&t_track, title)))     a->seconds += secs;
    if ((a = htable_find(&t_album, album_key))) a->seconds += secs;
    if (!valid_ts)
        return;
    long day = (long)(ts / 86400UL);
    for (int i = day_n - 1; i >= 0; i--)          /* tail first, like day_add */
        if (days[i].day == day) { days[i].secs += secs; break; }
    long rel = day - display_day0;
    if (rel >= 0 && rel < 7L * N_WEEKS) {
        int wi = (int)(rel / 7);
        if (wi >= n_weeks) wi = n_weeks - 1;
        week_secs[wi] += secs;
    }
}

/* ---- music in every minute (2026-11-29) ----
 * A day counts as all 1,440 minutes when every one of its minutes had
 * music in it, so a reboot or any gap under a minute never costs the day:
 * Midnight to Midnight, and the heatmap shows such a day as 24h 00m. Two
 * bitmaps: a line ending on day D can still reach back into D-1 (the song
 * that crossed midnight). */
static long          cov_day = -1;          /* the day in cov_bits[1] */
static unsigned char cov_bits[2][180];      /* [0] = cov_day - 1 */
static bool          cov_full;              /* some day was full */
static long          cov_first_full = -1;   /* the earliest full day */

static void __attribute__((unused)) cov_reset(void)
{
    cov_day = -1;
    cov_full = false;
    cov_first_full = -1;
    rb->memset(cov_bits, 0, sizeof(cov_bits));
}

static void __attribute__((unused)) cov_check(int k, long day)
{
    if (day < 0)
        return;
    for (int i = 0; i < 180; i++)
        if (cov_bits[k][i] != 0xFF)
            return;
    cov_full = true;
    if (cov_first_full < 0 || day < cov_first_full)
        cov_first_full = day;
    for (int i = day_n - 1; i >= 0; i--)
        if (days[i].day == day) { days[i].full = 1; break; }
}

static void __attribute__((unused)) cov_mark(unsigned long end, unsigned secs)
{
    long day = (long)(end / 86400UL);
    if (day != cov_day) {
        if (cov_day >= 0)
            cov_check(0, cov_day - 1);     /* nothing reaches back two days */
        if (cov_day >= 0 && day == cov_day + 1) {
            rb->memcpy(cov_bits[0], cov_bits[1], sizeof(cov_bits[0]));
        } else {
            if (cov_day >= 0)
                cov_check(1, cov_day);
            rb->memset(cov_bits[0], 0, sizeof(cov_bits[0]));
        }
        rb->memset(cov_bits[1], 0, sizeof(cov_bits[1]));
        cov_day = day;
    }
    if (!secs)
        return;
    if (secs > 86400U)
        secs = 86400U;
    unsigned long m1 = (end - 1) / 60UL;
    for (unsigned long m = (end - secs) / 60UL; m <= m1; m++) {
        long d = (long)(m / 1440UL);
        int k = (d == cov_day) ? 1 : (d == cov_day - 1) ? 0 : -1;
        if (k >= 0) {
            unsigned mi = (unsigned)(m % 1440UL);
            cov_bits[k][mi >> 3] |= (unsigned char)(1u << (mi & 7));
        }
    }
}

/* days still open at the end of a crunch: a complete one counts too */
static void __attribute__((unused)) cov_finish(void)
{
    if (cov_day < 0)
        return;
    cov_check(0, cov_day - 1);
    cov_check(1, cov_day);
}

/* a day's time as the heatmap shows it: never more than 24h, and 24h
 * only when every one of its minutes had music */
static unsigned __attribute__((unused)) day_shown_secs(const struct daycount *d)
{
    if (d->full)
        return 86400U;
    return d->secs > 86399U ? 86399U : d->secs;
}

/* read whole log, build aggregates. returns number of data lines, -1 on error */
static long wrapped_parse(void)
{
    if (!lrd_open(LOG_PATH))
        return -1;
    crunch_gen++;
    fam_n = 0;                   /* note the log's layout for line_at */
    fam_rec = true;
    fam_scrob = true;

    /* 640 like every other reader: a line truncated here but counted by the
     * year pre-scan would let the picker offer a year the parse then drops */
    char line[640];
    char *f[8];
    long lines = 0;

    while (lrd_line(line, sizeof(line))) {
        if (line[0] == '#' || line[0] == '\0')
            continue;
        int nf = split_tabs(line, f, 8);
        if (nf < 7)
            continue;
        ag_loc = lrd_line_off;   /* entries first seen here are named by this line */

        const char *artist = f[0];
        const char *album  = f[1];
        const char *title  = f[2];
        unsigned    length = (unsigned)parse_ul(f[4]);
        char        rating = f[5][0];
        unsigned long ts   = parse_ul(f[6]);

        bool valid_ts = (ts >= MIN_VALID_TS);
        if (filter_year && (!valid_ts || year_of_ts(ts) != filter_year))
            continue;

        if (artist[0] == '\0') artist = "(unknown)";
        if (title[0]  == '\0') title  = "(unknown)";

        bool listened = (rating == 'L' || rating == 'l');
        lines++;

        if (listened) {
            total_plays++;
            total_seconds += length;
            bool night = valid_ts && (ts % 86400UL) / 3600UL < 5;

            struct agg *a;
            a = htable_get(&t_artist, artist);
            if (a) { a->count++; a->seconds += length; if (night) a->night++; }
            a = htable_get(&t_track, title);
            if (a) {
                a->count++; a->seconds += length;
                if (night) a->night++;
                if (valid_ts && ts > a->last_ts) a->last_ts = ts;
                a->loc = ag_loc;
            }
            if (album[0]) {
                a = htable_get(&t_album, album);
                if (a) { a->count++; a->seconds += length; }
            }

            if (valid_ts)
                tally_time(ts, length);
            ACH_HOOK(ts, valid_ts, true, length, artist, title);
        } else {
            total_skips++;
            struct agg *a = htable_get(&t_track, title);
            if (a) ag_skip(a);
            ACH_HOOK(ts, valid_ts, false, 0, artist, title);
        }
    }
    lrd_close();
    fam_rec = false;
    ag_loc = LOC_NONE;
    return lines;
}

/* ---- fallback: read the core's playback.log directly ----
 * format per line: timestamp(sec):elapsed(ms):length(ms):path
 * metadata is derived from the path since there are no ID3 tags here.  */

static char *next_colon(char *s)
{
    while (*s && *s != ':') s++;
    return *s ? s + 1 : NULL;
}

/* locate a " - " (space-hyphen-space) separator; returns ptr to the space */
static const char *find_dash_sep(const char *s)
{
    for (; s[0]; s++)
        if (s[0] == ' ' && s[1] == '-' && s[2] == ' ')
            return s;
    return NULL;
}

/* skip a leading "NN", "NN.", "NN -", "NN_" track-number prefix; returns ptr */
static char *strip_tracknum(char *s)
{
    char *d = s;
    while (*d >= '0' && *d <= '9') d++;
    if (d != s) {
        while (*d == '.' || *d == ' ' || *d == '-' || *d == '_') d++;
        if (*d) return d;
    }
    return s;
}

/* skip a leading "NN." track-number on an artist field ONLY when a dot follows,
 * so playlist names like "01. Artist" collapse but "21 Savage"/"311" are kept */
static char *strip_tracknum_dot(char *s)
{
    char *d = s;
    while (*d >= '0' && *d <= '9') d++;
    if (d != s && *d == '.') {
        d++;
        while (*d == ' ' || *d == '_') d++;
        if (*d) return d;
    }
    return s;
}

/* Derive artist + title from a file path, preferring the filename's own
 * "Artist - Album - NN Title" convention over the (often format-named) folder:
 *   "/x/Velvet Antenna FLAC/Velvet Antenna - Peel - 01 Peel.flac" -> "Velvet Antenna","Peel"
 *   "/x/Artist - 01 Title.mp3"                              -> "Artist","Title"
 *   "/x/Velvet Antenna/02. Test Pattern.mp4" (no " - ")     -> "Velvet Antenna","Test Pattern"
 */
static void path_to_meta(const char *path, char *artist, int asz, char *title, int tsz)
{
    const char *last  = rb->strrchr(path, '/');
    const char *fname = last ? last + 1 : path;

    char stem[160];
    rb->strlcpy(stem, fname, sizeof(stem));
    char *dot = rb->strrchr(stem, '.');
    if (dot && dot != stem) *dot = '\0';           /* drop extension */

    const char *sep1 = find_dash_sep(stem);
    if (sep1) {
        /* artist = text before the first " - " (minus any "NN." playlist index) */
        int n = (int)(sep1 - stem);
        if (n > asz - 1) n = asz - 1;
        rb->memcpy(artist, stem, n);
        artist[n] = '\0';
        char *as = strip_tracknum_dot(artist);
        if (as != artist) rb->strlcpy(artist, as, asz);

        /* title = field after the album (2nd " - "), else after the 1st */
        char *after1 = (char *)(sep1 + 3);
        const char *sep2 = find_dash_sep(after1);
        char *tsrc = sep2 ? (char *)(sep2 + 3) : after1;
        rb->strlcpy(title, strip_tracknum(tsrc), tsz);
    } else {
        /* no "Artist - " in the name: fall back to the parent folder */
        if (last && last != path) {
            const char *ps = last - 1;
            while (ps > path && *ps != '/') ps--;
            if (*ps == '/') ps++;
            int i = 0;
            while (ps < last && i < asz - 1) artist[i++] = *ps++;
            artist[i] = '\0';
        } else {
            artist[0] = '\0';
        }
        rb->strlcpy(title, strip_tracknum(stem), tsz);
    }

    if (artist[0] == '\0') rb->strlcpy(artist, "(unknown)", asz);
    if (title[0]  == '\0') rb->strlcpy(title, fname, tsz);
}

/* ============================================================
 *  Database-backed metadata. playback.log lines carry only file
 *  paths; the guesswork above can't know albums at all (hence the
 *  legendary five-album library). When the tagcache is ready we
 *  resolve every file it knows ONCE - {path-hash -> artist, album,
 *  title}, strings pooled - and cache that to disk keyed to the
 *  DB's entry count, so later opens skip the (seeky) retrieves.
 *  Files the DB doesn't know fall back to path parsing.
 * ============================================================ */

#define DBMAP_PATH  "/.rockbox/wrapped_dbmap.dat"
#define DBMAP_MAGIC 0x57446233UL   /* "WDb3": names in 4-byte steps */

/* Rockbox names one file two ways: the database and resumed queues use
 * the volume form "/<HDD0>/Music/x.mp3", the file browser "/Music/x.mp3".
 * Fold the first volume onto the root so one song keeps one name. */
static const char *canon_path(const char *p)
{
    static const char vol0[] = "/<HDD0>";
    if (!rb->strncmp(p, vol0, sizeof(vol0) - 1) && p[sizeof(vol0) - 1] == '/')
        return p + sizeof(vol0) - 1;
    return p;
}

struct dbmap_ent {
    unsigned       hash;     /* hash_str of the full file path   */
    unsigned short artist;   /* pool offsets in DBMAP_UNIT steps; */
    unsigned short album;    /* 0 = unknown/empty                 */
    unsigned short title;
    unsigned short pad;
};

/* names are stored in 4-byte steps so 16-bit offsets reach 256 KB */
#define DBMAP_UNIT      4u
#define DBMAP_POOL_MAX  (0xFFFFu * DBMAP_UNIT)
#define DBMAP_MAX_FILES 65534            /* 16-bit slots: entry index + 1 */

static struct dbmap_ent *dbmap;
static unsigned short *dbmap_slots;  /* -> entry index + 1; 0 = empty */
static int       dbmap_n, dbmap_cap, dbmap_mask;
static char     *dbmap_pool;
static unsigned  dbmap_pool_used, dbmap_pool_cap;
static size_t    abuf_floor;         /* dbmap lives below this watermark,
                                        wrapped_reload resets down to it */
/* while the map is built: string hash -> pool offset (0 = empty slot), in
 * the top of the buffer that nothing else uses yet */
static unsigned short *dbmap_ih;
static unsigned  dbmap_ih_mask, dbmap_ih_n;

static unsigned dbmap_step(unsigned len)
{
    return (len + DBMAP_UNIT - 1) & ~(DBMAP_UNIT - 1);
}

/* intern a string in the pool (offset 0 = the empty string) */
static unsigned short dbmap_intern(const char *s)
{
    if (!s || !s[0])
        return 0;
    unsigned i = 0;
    if (dbmap_ih) {
        i = hash_str(s) & dbmap_ih_mask;
        while (dbmap_ih[i]) {
            if (!rb->strcmp(dbmap_pool + (unsigned)dbmap_ih[i] * DBMAP_UNIT, s))
                return dbmap_ih[i];
            i = (i + 1) & dbmap_ih_mask;
        }
    } else {                                /* no room for the table: scan */
        unsigned p = DBMAP_UNIT;
        while (p < dbmap_pool_used) {
            if (!rb->strcmp(dbmap_pool + p, s))
                return (unsigned short)(p / DBMAP_UNIT);
            p += dbmap_step(rb->strlen(dbmap_pool + p) + 1);
        }
    }
    unsigned len = rb->strlen(s) + 1;
    unsigned at = dbmap_pool_used;          /* always a whole step */
    if (at + dbmap_step(len) > dbmap_pool_cap || at / DBMAP_UNIT > 0xFFFFu)
        return 0;                           /* pool full: entry goes unknown */
    rb->memcpy(dbmap_pool + at, s, len);    /* the padding stays zero */
    dbmap_pool_used += dbmap_step(len);
    if (dbmap_ih && dbmap_ih_n < (dbmap_ih_mask + 1) / 4 * 3) {
        dbmap_ih[i] = (unsigned short)(at / DBMAP_UNIT);
        dbmap_ih_n++;
    }
    return (unsigned short)(at / DBMAP_UNIT);
}

static void dbmap_index(void)               /* (re)build the slot table */
{
    rb->memset(dbmap_slots, 0, (size_t)(dbmap_mask + 1) * sizeof(*dbmap_slots));
    for (int i = 0; i < dbmap_n; i++) {
        int s = (int)(dbmap[i].hash & dbmap_mask);
        while (dbmap_slots[s])
            s = (s + 1) & dbmap_mask;
        dbmap_slots[s] = (unsigned short)(i + 1);
    }
}

static const struct dbmap_ent *dbmap_get(const char *path)
{
    if (!dbmap_n)
        return NULL;
    unsigned h = hash_str(canon_path(path));
    int s = (int)(h & dbmap_mask);
    while (dbmap_slots[s]) {
        const struct dbmap_ent *e = &dbmap[dbmap_slots[s] - 1];
        if (e->hash == h)
            return e;                       /* hash collision risk accepted */
        s = (s + 1) & dbmap_mask;
    }
    return NULL;
}

static void dbmap_save(int db_entries)
{
    int fd = rb->open(DBMAP_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    unsigned long hdr[4] = { DBMAP_MAGIC, (unsigned long)db_entries,
                             (unsigned long)dbmap_n, dbmap_pool_used };
    rb->write(fd, hdr, sizeof(hdr));
    rb->write(fd, dbmap, (size_t)dbmap_n * sizeof(struct dbmap_ent));
    rb->write(fd, dbmap_pool, dbmap_pool_used);
    rb->close(fd);
}

/* a loaded map points inside its pool and every name ends there */
static bool dbmap_sane(void)
{
    if (dbmap_pool_used < DBMAP_UNIT || dbmap_pool_used % DBMAP_UNIT
        || dbmap_pool[dbmap_pool_used - 1] != '\0')
        return false;
    unsigned lim = dbmap_pool_used / DBMAP_UNIT;
    for (int i = 0; i < dbmap_n; i++)
        if (dbmap[i].artist >= lim || dbmap[i].album >= lim || dbmap[i].title >= lim)
            return false;
    return true;
}

/* set up the map: cached file if it matches the DB's current entry count,
 * else one full sweep of the database. Call once per plugin run, BEFORE
 * the aggregate tables are allocated (it eats the bottom of the buffer). */
static void dbmap_init(void)
{
    dbmap = NULL;
    dbmap_slots = NULL;
    dbmap_ih = NULL;
    dbmap_n = 0;

    struct tagcache_stat *stat = rb->tagcache_get_stat();
    if (!stat || !stat->ready || stat->total_entries <= 0)
        return;                             /* no DB: path parsing it is */
    int total = stat->total_entries;

    /* memory: a third of the buffer (the lists take all the rest) */
    size_t budget = abuf_sz / 3;
    dbmap_cap = total < DBMAP_MAX_FILES ? total : DBMAP_MAX_FILES;
    int slots = next_pow2(dbmap_cap + dbmap_cap / 2 + 1);
    size_t fixed = (size_t)dbmap_cap * sizeof(struct dbmap_ent)
                 + (size_t)slots * sizeof(*dbmap_slots) + 16;
    size_t need = fixed + 4096;
    if (need > budget)
        return;                             /* library too big: fall back */
    size_t pool_cap = budget - fixed;
    if (pool_cap > DBMAP_POOL_MAX)
        pool_cap = DBMAP_POOL_MAX;

    dbmap       = aalloc((size_t)dbmap_cap * sizeof(struct dbmap_ent));
    dbmap_slots = aalloc((size_t)slots * sizeof(*dbmap_slots));
    if (!dbmap || !dbmap_slots) {
        dbmap = NULL;
        return;
    }
    dbmap_mask = slots - 1;
    size_t pool_at = abuf_used;             /* the pool is the last piece */

    /* try the cache first */
    int fd = rb->open(DBMAP_PATH, O_RDONLY);
    if (fd >= 0) {
        unsigned long hdr[4];
        if (rb->read(fd, hdr, sizeof(hdr)) == sizeof(hdr)
            && hdr[0] == DBMAP_MAGIC && (int)hdr[1] == total
            && (int)hdr[2] > 0 && (int)hdr[2] <= dbmap_cap
            && hdr[3] >= DBMAP_UNIT && hdr[3] <= pool_cap
            && (dbmap_pool = aalloc(hdr[3])) != NULL) {
            int n = (int)hdr[2];
            dbmap_pool_cap = hdr[3];
            if (rb->read(fd, dbmap, n * sizeof(struct dbmap_ent))
                    == (ssize_t)(n * sizeof(struct dbmap_ent))
                && rb->read(fd, dbmap_pool, hdr[3]) == (ssize_t)hdr[3]) {
                dbmap_n = n;
                dbmap_pool_used = hdr[3];
                if (dbmap_sane()) {
                    dbmap_index();
                    rb->close(fd);
                    return;
                }
                dbmap_n = 0;
            }
            abuf_used = pool_at;            /* give the pool back */
        }
        rb->close(fd);
    }

    dbmap_pool = aalloc(pool_cap);
    if (!dbmap_pool) {
        dbmap = NULL;
        return;
    }
    dbmap_pool_cap = (unsigned)pool_cap;
    rb->memset(dbmap_pool, 0, DBMAP_UNIT);  /* offset 0 = "" */
    dbmap_pool_used = DBMAP_UNIT;

    /* the dedup table, from the top of the buffer (nothing lives there yet) */
    {
        size_t ih_slots = (size_t)next_pow2(dbmap_cap * 2);
        size_t ih_bytes = ih_slots * sizeof(*dbmap_ih);
        if (abuf_used + 4096 + ih_bytes <= abuf_sz) {
            dbmap_ih = (unsigned short *)(void *)
                       (((uintptr_t)(abuf + abuf_sz - ih_bytes)) & ~(uintptr_t)3);
            rb->memset(dbmap_ih, 0, ih_bytes);
            dbmap_ih_mask = (unsigned)ih_slots - 1;
            dbmap_ih_n = 0;
        }
    }

    /* full sweep: every file the DB knows, with artist/album/title.
     * Seeky on spinning rust, so it only ever happens when the DB
     * changed; progress so it doesn't look hung. */
    struct tagcache_search tcs;
    if (!rb->tagcache_search(&tcs, tag_filename)) {
        dbmap = NULL;
        dbmap_ih = NULL;
        return;
    }
    char fname[MAX_PATH], meta[160];
    while (dbmap_n < dbmap_cap
           && rb->tagcache_get_next(&tcs, fname, sizeof(fname))) {
        struct dbmap_ent *e = &dbmap[dbmap_n];
        e->hash = hash_str(canon_path(fname));
        e->pad  = 0;
        e->artist = rb->tagcache_retrieve(&tcs, tcs.idx_id, tag_artist,
                                          meta, sizeof(meta))
                        ? dbmap_intern(meta) : 0;
        e->album  = rb->tagcache_retrieve(&tcs, tcs.idx_id, tag_album,
                                          meta, sizeof(meta))
                        ? dbmap_intern(meta) : 0;
        e->title  = rb->tagcache_retrieve(&tcs, tcs.idx_id, tag_title,
                                          meta, sizeof(meta))
                        ? dbmap_intern(meta) : 0;
        dbmap_n++;
        if ((dbmap_n & 63) == 0 && !wrapped_quiet)
            rb->splashf(0, "Reading database... %d/%d", dbmap_n, total);
    }
    rb->tagcache_search_finish(&tcs);
    dbmap_ih = NULL;                        /* the table's memory is free again */
    /* keep only the part of the pool that holds names */
    abuf_used = pool_at + dbmap_pool_used;
    dbmap_pool_cap = dbmap_pool_used;
    if (dbmap_n > 0) {
        dbmap_index();
        dbmap_save(total);
    } else {
        dbmap = NULL;
    }
}

/* untagged markers the DB uses for missing fields */
static bool dbmap_real(const char *s)
{
    return s[0] && rb->strcmp(s, "<Untagged>") != 0;
}

/* artist/title (and album when known) for a logged path: database when it
 * knows the file, filename guesswork when it doesn't. Returns true when
 * `album` holds a real album name. */
static bool resolve_meta(const char *path, char *artist, char *title,
                         char *album)
{
    const struct dbmap_ent *e = dbmap_get(path);
    album[0] = '\0';
    if (e) {
        const char *ar = dbmap_pool + (unsigned)e->artist * DBMAP_UNIT;
        const char *ti = dbmap_pool + (unsigned)e->title * DBMAP_UNIT;
        const char *al = dbmap_pool + (unsigned)e->album * DBMAP_UNIT;
        if (dbmap_real(ar) && dbmap_real(ti)) {
            rb->strlcpy(artist, ar, NAME_MAX_LEN);
            rb->strlcpy(title, ti, NAME_MAX_LEN);
            if (dbmap_real(al))
                rb->strlcpy(album, al, NAME_MAX_LEN);
            return album[0] != '\0';
        }
    }
    path_to_meta(canon_path(path), artist, NAME_MAX_LEN, title, NAME_MAX_LEN);
    return false;
}

/* ---- pardons: log lines excused from judgment ----
 * A skip is a verdict the listener passes on a song; a crash, a dead
 * battery or a mid-song poweroff is a verdict the machine passes on
 * itself. Lines listed in /.rockbox/spun_pardons.txt ("timestamp:path",
 * matching the playback.log entry exactly; '#' comments allowed) count
 * as neither play nor skip. The log itself stays untouched - and
 * signed. Playback-log mode only: a .scrobbler.log stamps its rating
 * at event time, there is nothing to reinterpret. */
#define PARDON_PATH ROCKBOX_DIR "/spun_pardons.txt"
#define PARDON_MAX 16

static struct pardon { unsigned long ts; char path[MAX_PATH]; }
    pardons[PARDON_MAX];
static int pardon_n;

static void pardons_load(void)
{
    pardon_n = 0;
    int fd = rb->open(PARDON_PATH, O_RDONLY);
    if (fd < 0)
        return;
    char line[MAX_PATH + 32];
    while (pardon_n < PARDON_MAX
           && rb->read_line(fd, line, sizeof(line)) > 0) {
        if (line[0] == '#' || line[0] == '\0')
            continue;
        char *end = line + rb->strlen(line);
        while (end > line && (end[-1] == '\r' || end[-1] == '\n'))
            *--end = '\0';
        unsigned long ts = parse_ul(line);
        char *p = next_colon(line);
        if (!ts || !p || p[0] == '\0')
            continue;
        pardons[pardon_n].ts = ts;
        rb->strlcpy(pardons[pardon_n].path, p, MAX_PATH);
        pardon_n++;
    }
    rb->close(fd);
}

static bool pardoned(unsigned long ts, const char *path)
{
    for (int i = 0; i < pardon_n; i++)
        if (pardons[i].ts == ts && !rb->strcmp(pardons[i].path, path))
            return true;
    return false;
}

/* ---- names and files, read back from the log ----
 * A list entry knows only where a line that names it starts (agg.loc, an
 * offset into the family as the crunch read it). These read that one line
 * again, with a file handle of their own (never the shared reader), and
 * take the name or the file path from it exactly as the crunch did. */
static bool line_at(uint32_t loc, char *line, int sz)
{
    int k = 0;
    while (k < fam_n && loc >= fam_end[k])
        k++;
    if (loc == LOC_NONE || k >= fam_n)
        return false;
    uint32_t local = loc - (k ? fam_end[k - 1] : 0);
    char p[48];
    const char *path = fam_scrob ? LOG_PATH : PLAYBACK_LOG_PATH;
    if (!fam_scrob && fam_no[k]) {
        rb->snprintf(p, sizeof p, "%s_%04d.log", PLAYBACK_LOG_STEM, fam_no[k]);
        path = p;
    }
    int fd = rb->open(path, O_RDONLY);
    if (fd < 0)
        return false;
    int n = 0;
    if (rb->lseek(fd, (off_t)local, SEEK_SET) == (off_t)local) {
        static char raw[720];
        int got = rb->read(fd, raw, sizeof raw);
        for (int i = 0; i < got; i++) {         /* as lrd_line cuts a line */
            char c = raw[i];
            if (c == '\n')
                break;
            if (c != '\r' && n < sz - 1)
                line[n++] = c;
        }
    }
    line[n] = '\0';
    rb->close(fd);
    return n > 0;
}

/* an entry's line, taken apart: its artist, title and album (album "" when
 * the line has none) and, for the playback log, the file path in line[] */
static bool agg_line(const struct agg *a, char *line, int sz, char **path,
                     char *artist, char *title, char *album)
{
    *path = NULL;
    artist[0] = title[0] = album[0] = '\0';
    if (!a || !line_at(a->loc, line, sz))
        return false;
    if (fam_scrob) {
        char *f[8];
        if (split_tabs(line, f, 8) < 7)
            return false;
        rb->strlcpy(artist, f[0][0] ? f[0] : "(unknown)", NAME_MAX_LEN);
        rb->strlcpy(title,  f[2][0] ? f[2] : "(unknown)", NAME_MAX_LEN);
        rb->strlcpy(album,  f[1], NAME_MAX_LEN);
        return true;
    }
    char *p = line;
    if (!(p = next_colon(p)) || !(p = next_colon(p)) || !(p = next_colon(p)) || !p[0])
        return false;
    *path = p;
    if (!resolve_meta(p, artist, title, album))
        album[0] = '\0';
    return true;
}

/* an entry's name. Looked up once per crunch and kept: a page shows a
 * handful, and holds the pointers while it animates. */
#define NM_N 48
static struct {
    const struct agg *a;
    unsigned gen;
    char s[NAME_MAX_LEN];
} nm_cache[NM_N];
static int nm_next;

static const char * __attribute__((unused)) agg_name(const struct agg *a)
{
    if (!a)
        return "";
    for (int i = 0; i < NM_N; i++)
        if (nm_cache[i].a == a && nm_cache[i].gen == crunch_gen)
            return nm_cache[i].s;
    int slot = nm_next;
    nm_next = (nm_next + 1) % NM_N;
    nm_cache[slot].a = a;
    nm_cache[slot].gen = crunch_gen;
    char *s = nm_cache[slot].s;
    s[0] = '\0';
    char line[640], ar[NAME_MAX_LEN], ti[NAME_MAX_LEN], al[NAME_MAX_LEN];
    char *path;
    if (agg_line(a, line, sizeof line, &path, ar, ti, al))
        rb->strlcpy(s, a->kind == K_TRACK ? ti : a->kind == K_ARTIST ? ar
                       : al[0] ? al : ar, NAME_MAX_LEN);
    return s;
}

/* the file an entry's line names (songs: where they were last played from) */
static bool __attribute__((unused)) agg_path(const struct agg *a, char *out, int sz)
{
    char line[640], ar[NAME_MAX_LEN], ti[NAME_MAX_LEN], al[NAME_MAX_LEN];
    char *path;
    if (!agg_line(a, line, sizeof line, &path, ar, ti, al) || !path)
        return false;
    rb->strlcpy(out, canon_path(path), sz);
    return true;
}

/* a thin bar along the bottom edge while a whole pass over the log runs
 * (Year vs year): drawn over the page that is still up, from a quarter of
 * a second in, in the coming page's accent */
static long bar_t0;
static int  bar_w;
static void __attribute__((unused)) bar_start(void)
{
    bar_t0 = *rb->current_tick;
    bar_w = -1;
}

static void __attribute__((unused)) bar_step(uint32_t done, uint32_t total, unsigned col)
{
    if (!total || *rb->current_tick - bar_t0 < HZ / 4)
        return;
    int w = (int)((uint64_t)done * LCD_WIDTH / total);
    if (w > LCD_WIDTH)
        w = LCD_WIDTH;
    if (w <= bar_w + 3 && bar_w >= 0)
        return;
    rb->lcd_set_drawmode(DRMODE_SOLID);
    if (bar_w < 0) {
        rb->lcd_set_foreground(LCD_RGBPACK(18, 18, 22));
        rb->lcd_fillrect(0, LCD_HEIGHT - 4, LCD_WIDTH, 4);
    }
    rb->lcd_set_foreground(col);
    rb->lcd_fillrect(0, LCD_HEIGHT - 4, w, 4);
    rb->lcd_update_rect(0, LCD_HEIGHT - 4, LCD_WIDTH, 4);
    bar_w = w;
}

/* ---- year vs year (2026-12-02) ----
 * The crunch only notes which years have plays (cmp_seen). The two years
 * are counted when the page first shows (cmp_compute): one pass over the
 * log, like the week view's, into two counters per list entry. Songs and
 * artists only the other year had join the list uncounted (ag_lookup mode
 * 2), so the page is exact for as many songs as the list itself holds. */
struct ystat {
    int year;                   /* 0 = none */
    long secs, plays;
    int songs, artists;         /* distinct, as far as the list reaches */
    bool full;                  /* the list ran out: songs shows "N+" */
    int best_song_n, best_art_n;
    char best_song[NAME_MAX_LEN], best_art[NAME_MAX_LEN];
};
static struct ystat cmp_a, cmp_b;
static struct ystat *const cmp_cur = &cmp_a, *const cmp_prev = &cmp_b;
static uint16_t *cmp_y;         /* [entry * 2 + year]: plays (stops at 65,535) */
static int cmp_slots;           /* entries cmp_y covers; 0 = names not counted */
static uint64_t cmp_years;      /* bit y - 2005: a play in year y */
static int cmp_cur_y, cmp_prev_y;
static bool cmp_ready;          /* an earlier year with plays: the page shows */
static unsigned cmp_gen;        /* the crunch the counts belong to */

/* the year of a stamp; the days of the last year asked for are cached */
static long cy_d0 = 1, cy_d1 = 0;
static int cy_y;
static int cmp_year(unsigned long ts)
{
    long d = (long)(ts / 86400UL);
    if (d < cy_d0 || d >= cy_d1) {
        cy_y = year_of_ts(ts);
        cy_d0 = days_from_civil(cy_y, 1, 1);
        cy_d1 = days_from_civil(cy_y + 1, 1, 1);
    }
    return cy_y;
}

static void cmp_reset(void)
{
    cmp_years = 0;
    cmp_ready = false;
    cmp_cur_y = cmp_prev_y = 0;
}

/* every line, in the crunch: a play marks its year */
static void cmp_seen(unsigned long ts, bool valid, unsigned long el_ms,
                     unsigned long len_ms)
{
    if (!valid || !((len_ms == 0) || (el_ms * 2 >= len_ms) || (el_ms >= 240000UL)))
        return;
    int y = cmp_year(ts);
    if (y >= 2005 && y < 2005 + 64)
        cmp_years |= (uint64_t)1 << (y - 2005);
}

/* after the crunch: which two years the page compares */
static void cmp_finish(void)
{
    int cur = 0, prev = 0;
    if (filter_year) {
        if (filter_year >= 2005 && filter_year < 2005 + 64
            && ((cmp_years >> (filter_year - 2005)) & 1))
            cur = filter_year;
    } else {
        for (int b = 63; b >= 0 && !cur; b--)
            if ((cmp_years >> b) & 1)
                cur = 2005 + b;
    }
    for (int b = cur - 2005 - 1; cur && b >= 0 && !prev; b--)
        if ((cmp_years >> b) & 1)
            prev = 2005 + b;
    cmp_cur_y = cur;
    cmp_prev_y = prev;
    cmp_ready = cur && prev;
}

/* one more play of an entry in year k: its count there (0 = no entry) */
static int cmp_add(struct ystat *s, int k, struct htable *t, const char *name, int *distinct)
{
    struct agg *e = ag_lookup(t, name, 2);
    if (!e) {
        s->full = true;
        return 0;
    }
    uint16_t *c = &cmp_y[(size_t)(e - ag_items) * 2 + k];
    if (*c < 0xFFFF)
        (*c)++;
    if (*c == 1)
        (*distinct)++;
    return *c;
}

/* the page's numbers: counted once per crunch, when it first shows.
 * bar: the colour of the progress bar (0 = none). */
static void cmp_compute(unsigned bar)
{
    if (cmp_gen == crunch_gen)
        return;
    cmp_gen = crunch_gen;
    cmp_slots = 0;
    rb->memset(&cmp_a, 0, sizeof cmp_a);
    rb->memset(&cmp_b, 0, sizeof cmp_b);
    cmp_a.year = cmp_cur_y;
    cmp_b.year = cmp_prev_y;
    if (!cmp_cur_y || src_scrob)
        return;
    cmp_y = aalloc(AG_YVY_BYTES(ag_cap));
    if (cmp_y)
        cmp_slots = ag_cap;
    struct agg *best[2][2] = { { NULL, NULL }, { NULL, NULL } };
    uint32_t total = fam_n ? fam_end[fam_n - 1] : 0;
    unsigned long tm_sv_ts = tm_prev_ts;       /* own pass over the log */
    unsigned tm_sv_c = tm_carry_ms;
    tm_reset();
    bar_start();
    if (lrd_open_playback()) {
        static char line[640];
        char ab[NAME_MAX_LEN], tb[NAME_MAX_LEN], lb[NAME_MAX_LEN];
        while (lrd_line(line, sizeof line)) {
            if (line[0] == '#' || line[0] == '\0')
                continue;
            char *p = line;
            unsigned long ts = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            unsigned long el_ms = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            unsigned long len_ms = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            if (p[0] == '\0') continue;
            bool valid = ts >= MIN_VALID_TS;
            unsigned secs = tm_credit(ts, valid, el_ms);   /* every line, as the crunch */
            if (bar)
                bar_step(lrd_base, total, bar);
            if (!valid)
                continue;
            int y = cmp_year(ts);
            int k = y == cmp_a.year ? 0 : y == cmp_b.year ? 1 : -1;
            if (k < 0)
                continue;
            struct ystat *s = k ? &cmp_b : &cmp_a;
            s->secs += secs;
            if (!((len_ms == 0) || (el_ms * 2 >= len_ms) || (el_ms >= 240000UL)))
                continue;
            s->plays++;
            if (!cmp_slots)
                continue;
            ag_loc = lrd_line_off;      /* an entry added here is named by this line */
            resolve_meta(p, ab, tb, lb);
            int n = cmp_add(s, k, &t_track, tb, &s->songs);
            if (n > s->best_song_n) {
                s->best_song_n = n;
                best[k][0] = ag_lookup(&t_track, tb, 0);
            }
            n = cmp_add(s, k, &t_artist, ab, &s->artists);
            if (n > s->best_art_n) {
                s->best_art_n = n;
                best[k][1] = ag_lookup(&t_artist, ab, 0);
            }
        }
        lrd_close();
    }
    ag_loc = LOC_NONE;
    tm_prev_ts = tm_sv_ts;
    tm_carry_ms = tm_sv_c;
    for (int k = 0; k < 2; k++) {
        struct ystat *s = k ? &cmp_b : &cmp_a;
        rb->strlcpy(s->best_song, agg_name(best[k][0]), NAME_MAX_LEN);
        rb->strlcpy(s->best_art, agg_name(best[k][1]), NAME_MAX_LEN);
    }
}

/* a count the list could not hold all of: "1,536+" */
static void cmp_plus(const struct ystat *s, char *v, int sz)
{
    if (s->full)
        rb->strlcat(v, "+", sz);
}

/* change from a to b in % ("" when a is 0) */
static void cmp_pct(long a, long b, char *out, int sz)
{
    if (a <= 0) {
        out[0] = '\0';
        return;
    }
    long d = (b - a) * 100 / a;
    rb->snprintf(out, sz, "%s%ld%%", d > 0 ? "+" : "", d);
}

static long playback_parse(void)
{
    if (!lrd_open_playback())
        return -1;
    pardons_load();
    tm_reset();
    cov_reset();
    cmp_reset();
    crunch_gen++;
    fam_n = 0;                   /* note the family's layout for line_at */
    fam_rec = true;
    fam_scrob = false;

    char line[640];
    long lines = 0;

    while (lrd_line(line, sizeof(line))) {
        if (line[0] == '#' || line[0] == '\0')
            continue;

        char *p = line;
        unsigned long ts = parse_ul(p);
        if (!(p = next_colon(p))) continue;
        unsigned long el_ms = parse_ul(p);
        if (!(p = next_colon(p))) continue;
        unsigned long len_ms = parse_ul(p);
        if (!(p = next_colon(p))) continue;
        char *path = p;
        if (path[0] == '\0') continue;
        ag_loc = lrd_line_off;   /* entries first seen here are named by this line */

        bool valid_ts = (ts >= MIN_VALID_TS);
        unsigned elapsed = tm_credit(ts, valid_ts, el_ms);   /* every line */
        cmp_seen(ts, valid_ts, el_ms, len_ms);               /* its year has plays */
        if (filter_year && (!valid_ts || cmp_year(ts) != filter_year))
            continue;

        char artist[NAME_MAX_LEN], title[NAME_MAX_LEN], album[NAME_MAX_LEN];
        bool have_album = resolve_meta(path, artist, title, album);

        /* Last.fm rule: counts as a play if >=50% heard or >=4 minutes */
        bool listened = (len_ms == 0) || (el_ms * 2 >= len_ms) || (el_ms >= 240000UL);
        lines++;

        if (listened) {
            total_plays++;
            total_seconds += elapsed;
            bool night = valid_ts && (ts % 86400UL) / 3600UL < 5;

            struct agg *a, *aa;
            aa = a = htable_get(&t_artist, artist);
            if (a) { a->count++; a->seconds += elapsed; if (night) a->night++; }
            a = htable_get(&t_track, title);
            if (a) {
                a->count++; a->seconds += elapsed;
                if (night) a->night++;
                if (valid_ts && ts > a->last_ts) a->last_ts = ts;
                a->loc = ag_loc;         /* its latest play: file, cover, playlist */
                if (aa && !a->owner1) a->owner1 = (int)(aa - ag_items) + 1;
            }
            /* real albums when the database knows them; the artist bucket
             * keeps old logs of unknown files roughly useful */
            a = htable_get(&t_album, have_album ? album : artist);
            if (a) {
                a->count++; a->seconds += elapsed;
            }

            if (valid_ts)
                tally_time(ts, elapsed);
            ACH_HOOK(ts, valid_ts, true, elapsed, artist, title);
            if (valid_ts)
                cov_mark(ts, elapsed);
            ACH_TIME(ts, valid_ts, elapsed, true);
        } else {
            if (el_ms >= 5000 && !pardoned(ts, path)) {
                /* under 5s heard = a browsing tap, not a judgement on the
                 * song; a pardoned line was the machine's failure */
                total_skips++;
                struct agg *a = htable_get(&t_track, title);
                if (a) ag_skip(a);
                ACH_HOOK(ts, valid_ts, false, 0, artist, title);
            }
            /* not a play, but music was playing: its time counts */
            tm_add_unplayed(ts, valid_ts, elapsed, artist, title,
                            have_album ? album : artist);
            if (valid_ts)
                cov_mark(ts, elapsed);
            ACH_TIME(ts, valid_ts, elapsed, false);
        }
    }
    lrd_close();
    fam_rec = false;
    ag_loc = LOC_NONE;
    cov_finish();
    cmp_finish();
    return lines;
}

/* the value an entry ranks by under a given top_mode (<=0 = excluded) */
static int agg_metric(const struct agg *a, int mode)
{
    switch (mode) {
    case TOP_SKIPS: return a->skips;
    case TOP_LOYAL: return (a->skips == 0) ? a->count : 0;
    case TOP_REDIS: return (a->last_ts && a->last_ts <= redis_cutoff)
                           ? a->count : 0;
    case TOP_NIGHT: return a->night;
    default:        return a->count;
    }
}

/* the top `topn` entries of a kind by metric, into out[]: best first, and
 * among equals the one seen first in the log. One pass over the list. */
static int top_n(struct htable *t, struct agg **out, int topn, int mode)
{
    int got = 0;
    if (topn <= 0)
        return 0;
    AG_EACH(a, t->kind) {
        int v = agg_metric(a, mode);
        if (v <= 0)
            continue;
        if (got == topn && v <= agg_metric(out[got - 1], mode))
            continue;
        int pos = got < topn ? got++ : topn - 1;
        while (pos > 0 && agg_metric(out[pos - 1], mode) < v) {
            out[pos] = out[pos - 1];
            pos--;
        }
        out[pos] = a;
    }
    return got;
}

/* ---- civil date from unix-day index (Howard Hinnant's algorithm) ---- */
static void civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    long year = (long)yoe + era * 400;
    unsigned doy = doe - (365*yoe + yoe/4 - yoe/100);
    unsigned mp = (5*doy + 2)/153;
    unsigned day = doy - (153*mp+2)/5 + 1;
    unsigned month = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(year + (month <= 2));
    *m = (int)month;
    *d = (int)day;
}

/* unix-day index from a civil date (inverse of the above, same source) */
static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2u) / 5u + d - 1;
    unsigned doe = yoe * 365 + yoe/4 - yoe/100 + doy;
    return era * 146097 + (long)doe - 719468;
}

static int year_of_ts(unsigned long ts)
{
    int y, m, d;
    civil_from_days((long)(ts / 86400UL), &y, &m, &d);
    return y;
}

/* scan the active log once for the distinct calendar years it covers, newest
 * first; returns the count and fills years[] (up to maxy) */
static int collect_years(int *years, int maxy)
{
    bool scrobbler = src_scrob;
    if (scrobbler ? !lrd_open(LOG_PATH) : !lrd_open_playback())
        return 0;

    char line[640];
    char *f[8];
    int cnt = 0;
    while (lrd_line(line, sizeof(line))) {
        if (line[0] == '#' || line[0] == '\0')
            continue;
        unsigned long ts;
        if (scrobbler) {
            if (split_tabs(line, f, 8) < 7) continue;
            ts = parse_ul(f[6]);
        } else {
            ts = parse_ul(line);            /* first field of playback.log */
        }
        if (ts < MIN_VALID_TS) continue;
        int y = year_of_ts(ts);
        bool seen = false;
        for (int i = 0; i < cnt; i++) if (years[i] == y) { seen = true; break; }
        if (!seen && cnt < maxy) years[cnt++] = y;
    }
    lrd_close();
    for (int i = 0; i < cnt; i++)           /* sort descending (newest first) */
        for (int j = i + 1; j < cnt; j++)
            if (years[j] > years[i]) { int t = years[i]; years[i] = years[j]; years[j] = t; }
    return cnt;
}

static const char *month_abbr[] = {
    "", "Jan","Feb","Mar","Apr","May","Jun",
    "Jul","Aug","Sep","Oct","Nov","Dec"
};

/* "1234" -> "1,234" */
static void commafmt(long v, char *out, size_t outsz)
{
    char tmp[24];
    rb->snprintf(tmp, sizeof(tmp), "%ld", v < 0 ? -v : v);
    int len = rb->strlen(tmp);
    int o = 0;
    if (v < 0 && o < (int)outsz - 1) out[o++] = '-';
    for (int i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0 && o < (int)outsz - 1) out[o++] = ',';
        if (o < (int)outsz - 1) out[o++] = tmp[i];
    }
    out[o] = '\0';
}

/* ============================================================
 *  Rendering toolkit: gradients, AA shapes, vector numerals
 *  (16-bit RGB565; no framebuffer read, so we blend against the
 *   gradient analytically since we know every pixel's bg colour)
 * ============================================================ */

static int body_font = FONT_SYSFIXED;

#define COL_TEXT_LIGHT  LCD_RGBPACK(255, 255, 255)
#define COL_TEXT_DIM    LCD_RGBPACK(205, 210, 220)

struct theme {
    unsigned bg0, bg1;     /* vertical background gradient: top -> bottom   */
    unsigned num0, num1;   /* hero numeral gradient:        top -> bottom   */
    unsigned accent;       /* kickers, badges, highlights                   */
};

/* card order; themes[] below must match */
enum card_id {
    CARD_INTRO = 0,
    CARD_MINUTES,
    CARD_PLAYS,
    CARD_TOPARTIST,  /* optional: your #1 artist (hidden until shown in Pages) */
    CARD_ARTISTS,
    CARD_TOPSONG,    /* optional: your #1 song with its cover */
    CARD_SONGS,
    CARD_ALBUMS,
    CARD_CLOCK,      /* listening clock (restored by popular demand) */
    CARD_NIGHT,      /* the 3am club */
    CARD_SKIPS,
    CARD_LOYAL,      /* never skipped */
    CARD_REDIS,      /* rediscovery */
    CARD_YEAR,
    CARD_COMPARE,    /* year vs year: skipped while the log has one year */
    CARD_HEAT,       /* every-day heatmap */
    CARD_TYPE,       /* listening personality */
#ifdef WRAPPED_WITH_ACH
    CARD_ACH,        /* achievements summary; SELECT browses the badges */
#endif
    CARD_OUTRO,
    N_CARDS
};

#ifdef WRAPPED_WITH_ACH
/* implemented in achievements_core.h, included after this header */
static int ach_wrapped_card(int idx, int dir);
static int ach_browse(void);
static bool ach_set_wipe(void);
static bool ach_set_start_over(void);
static int spun_purge_backups(void);
#endif

/* vivid, Spotify-Wrapped-style palettes, one per card */
static const struct theme themes[N_CARDS] = {
    /* intro   */ { LCD_RGBPACK( 45, 22, 80), LCD_RGBPACK(120, 30,110),
                    LCD_RGBPACK(235,215,255), LCD_RGBPACK(255,180,235), LCD_RGBPACK(220,185,255) },
    /* minutes */ { LCD_RGBPACK(  8, 95, 92), LCD_RGBPACK( 22,158, 96),
                    LCD_RGBPACK(225,255,235), LCD_RGBPACK(130,245,175), LCD_RGBPACK(180,255,210) },
    /* plays   */ { LCD_RGBPACK( 78, 42,158), LCD_RGBPACK( 42, 78,188),
                    LCD_RGBPACK(240,235,255), LCD_RGBPACK(175,205,255), LCD_RGBPACK(210,200,255) },
    /* top art */ { LCD_RGBPACK(150, 30, 80), LCD_RGBPACK( 70, 14, 52),
                    LCD_RGBPACK(255,235,242), LCD_RGBPACK(255,170,195), LCD_RGBPACK(255,200,215) },
    /* artists */ { LCD_RGBPACK(190, 42, 96), LCD_RGBPACK(150, 28, 62),
                    LCD_RGBPACK(255,235,242), LCD_RGBPACK(255,170,195), LCD_RGBPACK(255,200,215) },
    /* top song*/ { LCD_RGBPACK( 22, 60,150), LCD_RGBPACK( 12, 32, 92),
                    LCD_RGBPACK(235,246,255), LCD_RGBPACK(160,215,255), LCD_RGBPACK(190,225,255) },
    /* tracks  */ { LCD_RGBPACK( 28, 82,178), LCD_RGBPACK( 20,150,190),
                    LCD_RGBPACK(235,246,255), LCD_RGBPACK(160,215,255), LCD_RGBPACK(190,225,255) },
    /* albums  */ { LCD_RGBPACK(190, 96, 18), LCD_RGBPACK(176,138, 20),
                    LCD_RGBPACK(255,244,225), LCD_RGBPACK(255,205,140), LCD_RGBPACK(255,225,170) },
    /* clock   */ { LCD_RGBPACK( 18, 84,104), LCD_RGBPACK( 20, 40, 84),
                    LCD_RGBPACK(225,250,252), LCD_RGBPACK(130,225,232), LCD_RGBPACK(150,230,235) },
    /* night   */ { LCD_RGBPACK( 20, 18, 70), LCD_RGBPACK(  6,  6, 26),
                    LCD_RGBPACK(255,250,225), LCD_RGBPACK(215,205,255), LCD_RGBPACK(255,225,140) },
    /* skips   */ { LCD_RGBPACK(180, 52, 52), LCD_RGBPACK(112, 28, 40),
                    LCD_RGBPACK(255,238,235), LCD_RGBPACK(255,175,165), LCD_RGBPACK(255,190,180) },
    /* loyal   */ { LCD_RGBPACK(140, 20, 90), LCD_RGBPACK( 60, 12, 50),
                    LCD_RGBPACK(255,235,245), LCD_RGBPACK(255,160,205), LCD_RGBPACK(255,140,200) },
    /* redis   */ { LCD_RGBPACK( 98, 76,140), LCD_RGBPACK( 44, 36, 78),
                    LCD_RGBPACK(245,240,255), LCD_RGBPACK(200,180,250), LCD_RGBPACK(215,190,255) },
    /* year    */ { LCD_RGBPACK( 16, 64, 96), LCD_RGBPACK( 12, 34, 44),
                    LCD_RGBPACK(230,255,240), LCD_RGBPACK(120,245,165), LCD_RGBPACK( 95,235,140) },
    /* compare */ { LCD_RGBPACK( 14, 62, 70), LCD_RGBPACK(  8, 30, 36),
                    LCD_RGBPACK(230,252,250), LCD_RGBPACK(130,230,220), LCD_RGBPACK(120,225,205) },
    /* heat    */ { LCD_RGBPACK( 14, 58, 34), LCD_RGBPACK(  6, 22, 14),
                    LCD_RGBPACK(230,255,238), LCD_RGBPACK(120,240,160), LCD_RGBPACK(110,235,150) },
    /* type    */ { LCD_RGBPACK(158, 20,104), LCD_RGBPACK( 54, 12, 92),
                    LCD_RGBPACK(255,235,248), LCD_RGBPACK(255,160,215), LCD_RGBPACK(255,150,210) },
#ifdef WRAPPED_WITH_ACH
    /* ach     */ { LCD_RGBPACK( 52, 38, 12), LCD_RGBPACK( 18, 11,  6),
                    LCD_RGBPACK(255,244,200), LCD_RGBPACK(255,196, 70), LCD_RGBPACK(255,185, 50) },
#endif
    /* outro   */ { LCD_RGBPACK(120, 30,110), LCD_RGBPACK( 45, 22, 80),
                    LCD_RGBPACK(235,215,255), LCD_RGBPACK(255,180,235), LCD_RGBPACK(220,185,255) },
};

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int isqrtl(long v)
{
    if (v <= 0) return 0;
    long x = v, y = (x + 1) >> 1;
    while (y < x) { x = y; y = (x + v / x) >> 1; }
    return (int)x;
}

/* lerp two RGB565 colours, t in 0..256 (0 -> a, 256 -> b) */
static unsigned blend565(unsigned a, unsigned b, int t)
{
    int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    int it = 256 - t;
    int r = (ar * it + br * t) >> 8;
    int g = (ag * it + bg * t) >> 8;
    int bl = (ab * it + bb * t) >> 8;
    return (unsigned)((r << 11) | (g << 5) | bl);
}

static unsigned grad_at(const struct theme *th, int y)
{
    int t = (clampi(y, 0, SCREEN_H - 1) * 256) / (SCREEN_H - 1);
    return blend565(th->bg0, th->bg1, t);
}

static void fill_gradient(const struct theme *th)
{
    rb->lcd_set_drawmode(DRMODE_SOLID);
    for (int y = 0; y < SCREEN_H; y++) {
        rb->lcd_set_foreground(grad_at(th, y));
        rb->lcd_hline(0, SCREEN_W - 1, y);
    }
}

/* repaint a horizontal band back to the gradient (to redraw over it) */
static void repaint_band(const struct theme *th, int y0, int h)
{
    rb->lcd_set_drawmode(DRMODE_SOLID);
    for (int y = y0; y < y0 + h; y++) {
        if (y < 0 || y >= SCREEN_H) continue;
        rb->lcd_set_foreground(grad_at(th, y));
        rb->lcd_hline(0, SCREEN_W - 1, y);
    }
}

/* squared distance from point (px,py) to segment (x1,y1)-(x2,y2), all in
 * glyph-local sub-pixel units; 64-bit intermediates guard against overflow */
static long seg_dist2(long px, long py, long x1, long y1, long x2, long y2)
{
    long vx = x2 - x1, vy = y2 - y1;
    long wx = px - x1, wy = py - y1;
    long c1 = vx * wx + vy * wy;
    if (c1 <= 0) { long dx = px - x1, dy = py - y1; return dx*dx + dy*dy; }
    long c2 = vx * vx + vy * vy;
    if (c2 <= c1) { long dx = px - x2, dy = py - y2; return dx*dx + dy*dy; }
    long projx = x1 + (long)(((long long)vx * c1) / c2);
    long projy = y1 + (long)(((long long)vy * c1) / c2);
    long dx = px - projx, dy = py - projy;
    return dx*dx + dy*dy;
}

#define SUBPX 16

/* AA filled disc; alpha 0..256 scales overall opacity */
static void draw_disc(const struct theme *th, int cx, int cy, int r,
                      unsigned col, int alpha)
{
    rb->lcd_set_drawmode(DRMODE_SOLID);
    long rU = (long)r * SUBPX;
    for (int yy = -r - 1; yy <= r + 1; yy++) {
        int ay = cy + yy;
        if (ay < 0 || ay >= SCREEN_H) continue;
        unsigned bg = grad_at(th, ay);
        long dyU = (long)yy * SUBPX;
        for (int xx = -r - 1; xx <= r + 1; xx++) {
            long dxU = (long)xx * SUBPX;
            int d = isqrtl(dxU*dxU + dyU*dyU);
            int diff = (int)(rU - d);
            int cov;
            if (diff >= SUBPX/2) cov = 256;
            else if (diff <= -SUBPX/2) cov = 0;
            else cov = ((diff + SUBPX/2) * 256) / SUBPX;
            cov = (cov * alpha) >> 8;
            if (cov <= 0) continue;
            if (cov > 256) cov = 256;
            rb->lcd_set_foreground(blend565(bg, col, cov));
            rb->lcd_drawpixel(cx + xx, ay);
        }
    }
}

/* AA rounded capsule (thick line with round caps), half-width hw px */
static void draw_capsule(const struct theme *th, int x1, int y1, int x2, int y2,
                         int hw, unsigned col)
{
    int minx = (x1 < x2 ? x1 : x2) - hw - 1;
    int maxx = (x1 > x2 ? x1 : x2) + hw + 1;
    int miny = (y1 < y2 ? y1 : y2) - hw - 1;
    int maxy = (y1 > y2 ? y1 : y2) + hw + 1;
    long X1 = (long)x1*SUBPX, Y1 = (long)y1*SUBPX;
    long X2 = (long)x2*SUBPX, Y2 = (long)y2*SUBPX;
    long hwU = (long)hw * SUBPX;
    rb->lcd_set_drawmode(DRMODE_SOLID);
    for (int ay = miny; ay <= maxy; ay++) {
        if (ay < 0 || ay >= SCREEN_H) continue;
        unsigned bg = grad_at(th, ay);
        long pyU = (long)ay*SUBPX + SUBPX/2;
        for (int ax = minx; ax <= maxx; ax++) {
            long pxU = (long)ax*SUBPX + SUBPX/2;
            int d = isqrtl(seg_dist2(pxU, pyU, X1, Y1, X2, Y2));
            int diff = (int)(hwU - d);
            int cov;
            if (diff >= SUBPX/2) cov = 256;
            else if (diff <= -SUBPX/2) cov = 0;
            else cov = ((diff + SUBPX/2) * 256) / SUBPX;
            if (cov <= 0) continue;
            if (cov > 256) cov = 256;
            rb->lcd_set_foreground(blend565(bg, col, cov));
            rb->lcd_drawpixel(ax, ay);
        }
    }
}

/* ---- vector numerals: rounded-segment glyphs, AA, vertical gradient ---- */

/* segment bits: a=1 b=2 c=4 d=8 e=16 f=32 g=64 */
static const unsigned char seg_digit[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static void draw_glyph(const struct theme *th, int gx, int gy, char c,
                       int cw, int ch, int sw)
{
    int hw = sw / 2; if (hw < 1) hw = 1;
    long X1[8], Y1[8], X2[8], Y2[8]; int ns = 0;
    long hwU = (long)hw * SUBPX;

    if (c >= '0' && c <= '9') {
        unsigned char seg = seg_digit[c - '0'];
        int xL = hw, xR = cw - hw, yT = hw, yM = ch/2, yB = ch - hw, gp = hw;
        #define SEG(a,b,cc,d) do{ X1[ns]=(long)(a)*SUBPX; Y1[ns]=(long)(b)*SUBPX; \
            X2[ns]=(long)(cc)*SUBPX; Y2[ns]=(long)(d)*SUBPX; ns++; }while(0)
        if (seg & 0x01) SEG(xL+gp, yT,    xR-gp, yT);
        if (seg & 0x02) SEG(xR,    yT+gp, xR,    yM-gp);
        if (seg & 0x04) SEG(xR,    yM+gp, xR,    yB-gp);
        if (seg & 0x08) SEG(xL+gp, yB,    xR-gp, yB);
        if (seg & 0x10) SEG(xL,    yM+gp, xL,    yB-gp);
        if (seg & 0x20) SEG(xL,    yT+gp, xL,    yM-gp);
        if (seg & 0x40) SEG(xL+gp, yM,    xR-gp, yM);
        #undef SEG
    } else if (c == ',') {
        int x = hw * 2;
        X1[0] = (long)x*SUBPX;      Y1[0] = (long)(ch-hw)*SUBPX;
        X2[0] = (long)(x-hw)*SUBPX; Y2[0] = (long)(ch-hw+sw)*SUBPX; ns = 1;
    } else if (c == ':') {
        int x = hw;
        X1[0]=X2[0]=(long)x*SUBPX; Y1[0]=Y2[0]=(long)(ch/3)*SUBPX;
        X1[1]=X2[1]=(long)x*SUBPX; Y1[1]=Y2[1]=(long)(2*ch/3)*SUBPX; ns = 2;
    } else {
        return;
    }

    int wlim = cw + hw;
    for (int py = 0; py < ch + sw; py++) {
        int ay = gy + py;
        if (ay < 0 || ay >= SCREEN_H) continue;
        unsigned bg = grad_at(th, ay);
        int gt = (ch > 1) ? clampi(py * 256 / (ch - 1), 0, 256) : 0;
        unsigned fg = blend565(th->num0, th->num1, gt);
        long pyU = (long)py*SUBPX + SUBPX/2;
        for (int px = 0; px < wlim; px++) {
            long pxU = (long)px*SUBPX + SUBPX/2;
            long best = 0x7fffffffL;
            for (int k = 0; k < ns; k++) {
                long d = seg_dist2(pxU, pyU, X1[k], Y1[k], X2[k], Y2[k]);
                if (d < best) best = d;
            }
            int d = isqrtl(best);
            int diff = (int)(hwU - d);
            int cov;
            if (diff >= SUBPX/2) cov = 256;
            else if (diff <= -SUBPX/2) cov = 0;
            else cov = ((diff + SUBPX/2) * 256) / SUBPX;
            if (cov <= 0) continue;
            if (cov > 256) cov = 256;
            rb->lcd_set_foreground(blend565(bg, fg, cov));
            rb->lcd_drawpixel(gx + px, ay);
        }
    }
}

static int char_adv(char c, int cw, int sw)
{
    if (c == ',' || c == ':') return sw * 3;
    return cw + sw;
}

static int number_width(const char *s, int cw, int sw)
{
    int w = 0;
    for (const char *p = s; *p; p++) w += char_adv(*p, cw, sw);
    if (w) w -= sw;
    return w;
}

/* draw a numeric string centred horizontally on cx, top at oy */
static void draw_number(const struct theme *th, int cx, int oy, const char *s,
                        int cw, int ch, int sw)
{
    int x = cx - number_width(s, cw, sw) / 2;
    for (const char *p = s; *p; p++) {
        draw_glyph(th, x, oy, *p, cw, ch, sw);
        x += char_adv(*p, cw, sw);
    }
}

/* percent sign built from two discs + a diagonal capsule */
static void draw_percent(const struct theme *th, int cx, int cy, int sz)
{
    unsigned col = th->num1;
    int r = sz / 6; if (r < 2) r = 2;
    int hw = sz / 14; if (hw < 2) hw = 2;
    int x0 = cx - sz/2, y0 = cy - sz/2, x1 = cx + sz/2, y1 = cy + sz/2;
    draw_capsule(th, x0 + r, y1 - r, x1 - r, y0 + r, hw, col);
    draw_disc(th, x0 + r, y0 + r, r, col, 256);
    draw_disc(th, x1 - r, y1 - r, r, col, 256);
}

/* ---- text helpers (drawn transparently over the gradient) ---- */

static void center_text(int y, const char *s, unsigned color)
{
    int w, h;
    rb->lcd_setfont(body_font);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_getstringsize(s, &w, &h);
    rb->lcd_set_foreground(color);
    rb->lcd_putsxy((SCREEN_W - w) / 2, y, s);
}

/* two texts on one centred line, each with its own colour */
static void center_text2(int y, const char *a, unsigned ca,
                                const char *b, unsigned cb)
{
    int wa, wb, h;
    rb->lcd_setfont(body_font);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_getstringsize(a, &wa, &h);
    rb->lcd_getstringsize(b, &wb, &h);
    int x = (SCREEN_W - wa - wb) / 2;
    rb->lcd_set_foreground(ca);
    rb->lcd_putsxy(x, y, a);
    rb->lcd_set_foreground(cb);
    rb->lcd_putsxy(x + wa, y, b);
}

/* centred, lightly letter-spaced label for that premium "kicker" tracking */
static void kicker(int y, const char *s, unsigned color)
{
    const int sp = 2;
    int total = 0, cw, ch;
    char b[2] = {0, 0};
    rb->lcd_setfont(body_font);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_set_foreground(color);
    for (const char *p = s; *p; p++) {
        b[0] = *p; rb->lcd_getstringsize(b, &cw, &ch); total += cw + sp;
    }
    total -= sp;
    int x = (SCREEN_W - total) / 2;
    for (const char *p = s; *p; p++) {
        b[0] = *p; rb->lcd_getstringsize(b, &cw, &ch);
        rb->lcd_putsxy(x, y, b); x += cw + sp;
    }
}

static void accent_underline(const struct theme *th, int y)
{
    draw_capsule(th, SCREEN_W/2 - 16, y, SCREEN_W/2 + 16, y, 2, th->accent);
}

/* copy s into out, truncating with ".." if wider than maxw px */
static void fit_text(const char *s, int maxw, char *out, int outsz)
{
    int w, h;
    rb->lcd_setfont(body_font);
    rb->strlcpy(out, s, outsz);
    rb->lcd_getstringsize(out, &w, &h);
    if (w <= maxw) return;
    int len = rb->strlen(out);
    while (len > 2) {
        len--; out[len] = '\0';
        rb->lcd_getstringsize(out, &w, &h);
        if (w <= maxw - 10) break;
    }
    if (len >= 2) { out[len-1] = '.'; out[len] = '.'; out[len+1] = '\0'; }
}

/* ---- deck customization: hidden cards ----
 * One bit per card enum id, persisted in wrapped_hide.dat. Purely
 * cosmetic state: a future version that reorders the deck merely hides
 * different cards until the owner re-picks. The intro, the outro and
 * the interactive cards (year, achievements) are structural and stay. */
#define HIDE_DAT_PATH  "/.rockbox/wrapped_hide.dat"
#define HIDE_DAT_MAGIC  0x57486432UL  /* "WHd2": with the two optional pages */
#define HIDE_DAT_MAGIC1 0x57486431UL  /* "WHd1": the 16-page layout */
static uint32_t hide_mask;

static bool card_hideable(int idx)
{
    if (idx == CARD_INTRO || idx == CARD_OUTRO || idx == CARD_YEAR)
        return false;
#ifdef WRAPPED_WITH_ACH
    if (idx == CARD_ACH)
        return false;
#endif
    return true;
}

/* hidden by you (Settings > Pages) */
static bool card_user_hidden(int idx)
{
    return card_hideable(idx) && ((hide_mask >> idx) & 1);
}

/* left out of the deck: hidden by you, or nothing to show */
static bool card_hidden(int idx)
{
    return card_user_hidden(idx) || (idx == CARD_COMPARE && !cmp_ready);
}

#define HIDE_OPTIN ((1u << CARD_TOPARTIST) | (1u << CARD_TOPSONG))

/* a WHd1 mask (16-page layout) in today's numbering: top artists and on moved */
static uint32_t __attribute__((unused)) hide_v1(uint32_t v)
{
    return (v & 7u) | (((v >> 3) & 1u) << CARD_ARTISTS)
         | (((v >> 4) & 0xFFu) << CARD_SONGS)       /* top songs .. year */
         | ((v >> 12) << CARD_HEAT);                /* heat and on */
}

static void hide_load(void)
{
    hide_mask = HIDE_OPTIN;            /* the optional pages start hidden */
    int fd = rb->open(HIDE_DAT_PATH, O_RDONLY);
    if (fd < 0)
        return;
    uint32_t m = 0, v = 0;
    if (rb->read(fd, &m, 4) == 4 && rb->read(fd, &v, 4) == 4) {
        if (m == HIDE_DAT_MAGIC)
            hide_mask = v;
        else if (m == HIDE_DAT_MAGIC1)
            hide_mask = hide_v1(v) | HIDE_OPTIN;
    }
    rb->close(fd);
}

static void hide_save(void)
{
    int fd = rb->open(HIDE_DAT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    uint32_t m = HIDE_DAT_MAGIC;
    rb->write(fd, &m, 4);
    rb->write(fd, &hide_mask, 4);
    rb->close(fd);
}

/* ---- settings (the page after the outro) ----
 * wrapped_hide.dat keeps the hidden-card bits; the rest lives here. Taste,
 * not history: "Start over" leaves both alone. Zero = default, so a short
 * or older file reads back as defaults for whatever it lacks. */
#define SPUN_CFG_PATH  "/.rockbox/spun_settings.dat"
#define SPUN_CFG_MAGIC 0x53705331UL   /* "SpS1" */
enum { OPEN_ASK = 0, OPEN_NEWEST, OPEN_ALLTIME, OPEN_N };
static int log_latest_year;     /* newest year in the log, 0 = not known */
static bool log_empty;          /* the last load found nothing logged */

/* a yes/no a double-tap can't answer: presses in the first half second
 * are dropped before the question even appears */
static bool spun_yes(const struct text_message *msg) __attribute__((unused));
static bool spun_yes(const struct text_message *msg)
{
    rb->sleep(HZ / 2);
    rb->button_clear_queue();
    return rb->gui_syncyesno_run(msg, NULL, NULL) == YESNO_YES;
}
static struct {
    uint8_t deck_open;      /* OPEN_*: what the deck shows on a multi-year log */
    uint8_t badge_bydate;   /* badge browser order: 1 = unlock date */
    uint8_t look;           /* 0 Classic, 1 Bold, 2 Poster (spun_look.h) */
    uint8_t transition;     /* 0 Smooth (the morph), 1 Classic (the wipe) */
    uint8_t spare[4];
} spun_cfg;

static void spun_cfg_load(void)
{
    rb->memset(&spun_cfg, 0, sizeof spun_cfg);
    int fd = rb->open(SPUN_CFG_PATH, O_RDONLY);
    if (fd < 0)
        return;
    uint32_t m = 0;
    if (rb->read(fd, &m, 4) == 4 && m == SPUN_CFG_MAGIC)
        rb->read(fd, &spun_cfg, sizeof spun_cfg);
    rb->close(fd);
    if (spun_cfg.deck_open >= OPEN_N)
        spun_cfg.deck_open = OPEN_ASK;
    spun_cfg.badge_bydate = spun_cfg.badge_bydate ? 1 : 0;
    if (spun_cfg.look > 2)
        spun_cfg.look = 0;
    if (spun_cfg.transition > 1)
        spun_cfg.transition = 0;
}

static void spun_cfg_save(void)
{
    int fd = rb->open(SPUN_CFG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    uint32_t m = SPUN_CFG_MAGIC;
    rb->write(fd, &m, 4);
    rb->write(fd, &spun_cfg, sizeof spun_cfg);
    rb->close(fd);
}

/* The achievement watcher is paused while Spun runs (the loader suspends a
 * resident plugin and resumes it after), so the settings page talks to it
 * through files it reads on the way back in. While achwatch_off exists the
 * watcher stays down, at boot and on resume; achwatch_test holds the press
 * ticks (int32 each) of "Send test toast". */
#define ACHWATCH_OFF_FLAG  "/.rockbox/achwatch_off"
#define ACHWATCH_TEST_REQ  "/.rockbox/achwatch_test"
#define ACHWATCH_TEST_MAX  8

/* pill-style page indicator at the bottom (hidden cards get no dot) */
static void page_dots(int idx, const struct theme *th)
{
    int y = SCREEN_H - 11, dot = 5, cur = 15, gap = 5;
    int totw = -gap;
    for (int i = 0; i < N_CARDS; i++) {
        if (card_hidden(i)) continue;
        totw += ((i == idx) ? cur : dot) + gap;
    }
    int x = (SCREEN_W - totw) / 2;
    for (int i = 0; i < N_CARDS; i++) {
        if (card_hidden(i)) continue;
        int w = (i == idx) ? cur : dot;
        unsigned c = (i == idx) ? th->accent
                                 : blend565(grad_at(th, y), LCD_RGBPACK(255,255,255), 70);
        draw_capsule(th, x + 2, y, x + w - 2, y, 2, c);
        x += w + gap;
    }
}

/* ease-out-quad value at frame fr of frames toward target */
static long ease_val(long target, int fr, int frames)
{
    long inv = frames - fr;
    return target - (target * inv * inv) / ((long)frames * frames);
}

/* abort-worthy buttons during an animation -> hand them back to the loop.
 * BUTTON_REPEAT is masked off: continuous wheel rotation posts repeat-
 * flagged scroll events, which must count as navigation too. */
static bool nav_button(int b)
{
    if (b == SYS_USB_CONNECTED)
        return true;
    b &= ~BUTTON_REPEAT;
    return b == BUTTON_SCROLL_FWD || b == BUTTON_SCROLL_BACK ||
           b == BUTTON_LEFT || b == BUTTON_RIGHT ||
           b == BUTTON_MENU || b == BUTTON_SELECT;
}

/* ---- saved pages ----
 * Everything goes into /wrapped_cards under a name nothing has yet, so a
 * page saved earlier is never overwritten: "<stem><ext>", then
 * "<stem> 2<ext>", "<stem> 3<ext>"... */
static void __attribute__((unused)) card_fresh(char *out, size_t sz,
                                               const char *stem, const char *ext)
{
    rb->snprintf(out, sz, "/wrapped_cards/%s%s", stem, ext);
    for (int n = 2; n < 10000 && (rb->file_exists(out) || rb->dir_exists(out)); n++)
        rb->snprintf(out, sz, "/wrapped_cards/%s %d%s", stem, n, ext);
}

/* when a save happened: "2026-12-02 1914" (a player without a clock: "undated") */
static void __attribute__((unused)) card_stamp(char *out, size_t sz)
{
    struct tm *tm = rb->get_time();
    if (tm && tm->tm_year >= 100)
        rb->snprintf(out, sz, "%04d-%02d-%02d %02d%02d", tm->tm_year + 1900,
                     tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min);
    else
        rb->strlcpy(out, "undated", sz);
}

#ifdef HAVE_SCREENDUMP
static bool card_bmp(const char *dst);
#endif

/* PLAY saves the page on screen: /wrapped_cards/card <when>.bmp
 * (rb->screen_dump, our own addition to the plugin API, is the way out for
 * screens card_bmp() does not write itself) */
static void save_card(void)
{
#ifdef HAVE_SCREENDUMP
    char when[24], stem[32], dst[MAX_PATH];
    rb->mkdir("/wrapped_cards");
    card_stamp(when, sizeof when);
    rb->snprintf(stem, sizeof stem, "card %s", when);
    card_fresh(dst, sizeof dst, stem, ".bmp");
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(true);
#endif
    bool ok = card_bmp(dst);
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(false);
#endif
    rb->splash(HZ * 2/3, ok ? "Saved in /wrapped_cards" : "Could not save");
#else
    rb->splash(HZ, "No screendump in this build");
#endif
}

/* deck export renders every card once: animations jump straight to their
 * final frame so the screendumps show finished cards */
static bool export_mode;

#ifdef HAVE_SCREENDUMP
/* screen_dump() names its file "dump <datetime>.bmp" in the root and offers
 * no say in the matter; claim the newest one and give it a sane name */
static bool dump_claim(const char *dst)
{
    DIR *d = rb->opendir("/");
    if (!d)
        return false;
    char newest[MAX_PATH];
    unsigned long best = 0;
    struct dirent *e;
    newest[0] = '\0';
    while ((e = rb->readdir(d)) != NULL) {
        int len = rb->strlen(e->d_name);
        if (len < 9 || rb->strncmp(e->d_name, "dump", 4)
            || rb->strcasecmp(e->d_name + len - 4, ".bmp"))
            continue;
        struct dirinfo info = rb->dir_get_info(d, e);
        if ((unsigned long)info.mtime >= best) {
            best = (unsigned long)info.mtime;
            rb->snprintf(newest, sizeof(newest), "/%s", e->d_name);
        }
    }
    rb->closedir(d);
    if (!newest[0])
        return false;
    rb->remove(dst);                     /* re-exports overwrite */
    return rb->rename(newest, dst) == 0;
}
#endif

/* A page as a BMP, written straight to its place through a buffer that goes
 * out only when full, so the disk gets a few large whole-sector pieces.
 * screen_dump() writes 240 small pieces into a new file in the root folder,
 * which then had to be found and renamed: 16-18 s a page on a hard-disk
 * Video. The file is byte for byte screen_dump()'s (16-bit RGB565,
 * bottom-up); other screens keep that route. */
#ifdef HAVE_SCREENDUMP
static bool card_bmp(const char *dst)
{
#if LCD_DEPTH == 16 && LCD_PIXELFORMAT == RGB565 && defined(ROCKBOX_LITTLE_ENDIAN)
    struct viewport *vp = rb->lcd_set_viewport(NULL);
    if (vp && vp->buffer && vp->buffer->fb_ptr) {
        const fb_data *fb = vp->buffer->fb_ptr;
        ptrdiff_t st = LCD_NATIVE_STRIDE(vp->buffer->stride);
        const int row = LCD_WIDTH * 2;                      /* a multiple of 4 at 320 */
        const unsigned long data = (unsigned long)row * LCD_HEIGHT, head = 54 + 12;
        unsigned char *b = (unsigned char *)lrd_buf;        /* the log reader's buffer is idle */
        const int cap = (int)sizeof(lrd_buf);               /* 16 KB: whole sectors of any size */
        int n = 0;
#define P16(v) do { b[n++] = (v) & 0xFF; b[n++] = ((v) >> 8) & 0xFF; } while (0)
#define P32(v) do { P16((v) & 0xFFFF); P16(((v) >> 16) & 0xFFFF); } while (0)
        b[n++] = 'B'; b[n++] = 'M';
        P32(head + data); P32(0UL); P32(head);
        P32(40UL); P32((unsigned long)LCD_WIDTH); P32((unsigned long)LCD_HEIGHT);
        P16(1); P16(16); P32(3UL);                          /* 16 bits, BI_BITFIELDS */
        P32(data); P32(0x0EC4UL); P32(0x0EC4UL); P32(3UL); P32(3UL);
        P32(0xF800UL); P32(0x07E0UL); P32(0x001FUL);        /* red, green, blue masks */
#undef P16
#undef P32
        int fd = rb->open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0)
            return false;
        bool ok = true;
        for (int y = LCD_HEIGHT - 1; ok && y >= 0; y--) {   /* BMP rows go bottom up */
            const unsigned char *p = (const unsigned char *)(fb + y * st);
            int left = row;
            while (ok && left > 0) {
                int k = cap - n < left ? cap - n : left;
                rb->memcpy(b + n, p, k);
                n += k;
                p += k;
                left -= k;
                if (n == cap) {                             /* full: out in one piece */
                    ok = rb->write(fd, b, n) == n;
                    n = 0;
                }
            }
        }
        if (ok && n)
            ok = rb->write(fd, b, n) == n;
        if (rb->close(fd) < 0)
            ok = false;
        return ok;
    }
#endif
    rb->screen_dump();
    return dump_claim(dst);
}
#endif /* HAVE_SCREENDUMP */

/* render every card in its finished state and save each one;
 * "Save all pages" on the settings page */
static int draw_card(int idx, int dir);

static void export_deck(void)
{
#ifdef HAVE_SCREENDUMP
    char when[24], run[MAX_PATH - 16];
    rb->mkdir("/wrapped_cards");
    card_stamp(when, sizeof when);
    card_fresh(run, sizeof run, when, "");   /* this run's own folder */
    rb->mkdir(run);
    export_mode = true;
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    /* PortalPlayer targets idle at 24-30MHz; unboosted, each card takes
     * tens of seconds to render and convert */
    rb->cpu_boost(true);
#endif
    int saved = 0, total = 0, nth = 0;
    for (int i = 0; i < N_CARDS; i++)
        if (!card_hidden(i)) total++;
    for (int i = 0; i < N_CARDS; i++) {
        if (card_hidden(i))              /* hidden from the deck, hidden */
            continue;                    /* from the export too          */
        rb->splashf(0, "Saving page %d of %d...", ++nth, total);
        draw_card(i, 0);
        char dst[MAX_PATH];
        rb->snprintf(dst, sizeof(dst), "%s/card_%02d.bmp", run, i + 1);
        if (card_bmp(dst))
            saved++;
        rb->button_clear_queue();        /* nav during export goes nowhere */
    }
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(false);
#endif
    export_mode = false;
    rb->splashf(HZ * 2, "%d pages saved in /wrapped_cards", saved);
#else
    rb->splash(HZ, "No screendump in this build");
#endif
}

/* Push the fully-rendered back-buffer to the LCD. dir 0 = plain flush;
 * dir +1/-1 = reveal it as a vertical wipe in that direction (a cheap
 * transition: no re-render, just stream out columns of the new frame). */
#ifdef WRAPPED_WITH_LOOKS
static bool look_morph(void);      /* spun_look.h: the page morph */
#endif
/* ---- animation pacing ----
 * A page's animation is a timeline of F frames, ft ticks apart. A player
 * that draws a frame slower than that (the Video pushes every one through
 * its video chip) skips ahead, so the animation takes the same time with
 * fewer frames instead of several times longer. */
static long anim_t0;
static int __attribute__((unused)) anim_next(int fr, int F, int ft)
{
    long now = *rb->current_tick;
    if (fr <= 0)
        anim_t0 = now;          /* the first frame is up: the clock starts */
    if (fr >= F)
        return F + 1;
    int want = (int)((now - anim_t0) / ft);
    if (want > F)
        want = F;
    return want > fr + 1 ? want : fr + 1;
}

static void present_card(int dir)
{
#ifdef WRAPPED_WITH_LOOKS
    if (dir != 0 && look_morph())   /* Bold / Poster: page morph */
        return;
#endif
    if (dir == 0) { rb->lcd_update(); return; }
    /* a 24 px strip a tick; a player that pushes pixels slower takes wider
     * strips, so the wipe lasts as long */
    const int step = 24;
    long t0 = *rb->current_tick;
    int done = 0;
    while (done < SCREEN_W) {
        int want = (int)(*rb->current_tick - t0 + 1) * step;
        if (want < done + step)
            want = done + step;
        if (want > SCREEN_W)
            want = SCREEN_W;
        rb->lcd_update_rect(dir > 0 ? done : SCREEN_W - want, 0, want - done, SCREEN_H);
        done = want;
        rb->sleep(1);
    }
}

/* ============================================================
 *  Card rendering
 * ============================================================ */

/* ---- listening type: four axes, 0..100, and where each tips ----
 * 2026-12-02: devotee tips at 30% of plays on the top artist (was 45),
 * and repeater is the share of plays going to the most-played tenth of
 * the songs, tipping at 40 (was the share of plays that were replays,
 * which is over 90% for anyone with a few weeks of log). */
#define TYPE_MID_DEVOTEE   30
#define TYPE_MID_REPEATER  40
#define TYPE_MID_COMMITTED 78
#define TYPE_MID_NIGHT      8
#define TT_CAP 1024

/* share (0..100) of all plays that went to the most-played tenth of the
 * songs: favourites on repeat score high, plays spread over the library
 * score low. A histogram of play counts, no sort. */
static int __attribute__((unused)) top_tenth_share(void)
{
    static unsigned hist[TT_CAP];
    rb->memset(hist, 0, sizeof hist);
    long total = 0, big_sum = 0;
    int n = 0, big_n = 0;
    AG_EACH(a, K_TRACK) {
        long c = a->count;
        if (c <= 0)
            continue;
        n++;
        total += c;
        if (c >= TT_CAP) { big_n++; big_sum += c; }
        else hist[c]++;
    }
    if (!total)
        return 0;
    int k = n / 10 > 0 ? n / 10 : 1;
    long top = 0;
    if (big_n) {                    /* the biggest first (rare: 1024+ plays) */
        int take = big_n < k ? big_n : k;
        top += big_sum * take / big_n;
        k -= take;
    }
    for (int c = TT_CAP - 1; c > 0 && k > 0; c--) {
        int take = (int)hist[c] < k ? (int)hist[c] : k;
        top += (long)take * c;
        k -= take;
    }
    return (int)(top * 100 / total);
}

static void __attribute__((unused)) type_axes(int val[4])
{
    struct agg *a1[1];
    long total = total_plays + total_skips, night = 0;
    for (int i = 0; i < 5; i++)
        night += hour_hist[i];
    val[0] = (total_plays && top_n(&t_artist, a1, 1, TOP_PLAYS) == 1)
             ? (int)((long)a1[0]->count * 100 / total_plays) : 0;
    /* repeater: favourites' share, or 2x the plays per song (a small
     * library on constant repeat spreads its plays evenly) */
    val[1] = 0;
    if (total_plays && unique_tracks > 0) {
        long pps = total_plays * 2 / unique_tracks;
        int tt = top_tenth_share();
        val[1] = tt > pps ? tt : (int)(pps > 100 ? 100 : pps);
    }
    val[2] = total ? (int)(total_plays * 100 / total) : 100;
    val[3] = total_plays ? (int)(night * 100 / total_plays) : 0;
}

static int hero_band_y, hero_band_h;

/* animated count-up of a hero number in the hero band; returns nav btn or 0 */
static int animate_count(const struct theme *th, int cx, int oy, int cw, int ch,
                         int sw, long target)
{
    if (export_mode) {
        char f[24];
        commafmt(target, f, sizeof f);
        repaint_band(th, hero_band_y, hero_band_h);
        draw_number(th, cx, oy, f, cw, ch, sw);
        rb->lcd_update_rect(0, hero_band_y, SCREEN_W, hero_band_h);
        return 0;
    }
    int frames = 16;
    for (int fr = 0; fr <= frames; fr = anim_next(fr, frames, 3)) {
        long val = ease_val(target, fr, frames);
        char b[24]; commafmt(val, b, sizeof b);
        repaint_band(th, hero_band_y, hero_band_h);
        draw_number(th, cx, oy, b, cw, ch, sw);
        rb->lcd_update_rect(0, hero_band_y, SCREEN_W, hero_band_h);
        int btn = rb->button_get_w_tmo(HZ / 50);
        if (nav_button(btn)) {
            char f[24]; commafmt(target, f, sizeof f);
            repaint_band(th, hero_band_y, hero_band_h);
            draw_number(th, cx, oy, f, cw, ch, sw);
            rb->lcd_update_rect(0, hero_band_y, SCREEN_W, hero_band_h);
            return btn;
        }
    }
    return 0;
}

/* ---- album cover art (folder images, scaled to thumbnails) ---- */
#define ART_PX 30
static fb_data      art_data[5][ART_PX * ART_PX];
static struct bitmap art_bm[5];

static const char *art_names[] = {
    "cover.bmp", "folder.bmp", "cover.jpg", "folder.jpg", "Folder.jpg",
    "cover.jpeg", "albumart.jpg", "front.jpg",
};

/* probe `dir` for a known cover filename; decode scaled into slot `slot`.
 * returns true and fills art_bm[slot] on success. */
static bool load_cover(const char *dir, int slot)
{
    if (!dir || !dir[0]) return false;
    char path[MAX_PATH + 24];
    int fmt = FORMAT_NATIVE | FORMAT_RESIZE | FORMAT_KEEP_ASPECT;
    for (unsigned k = 0; k < sizeof(art_names)/sizeof(art_names[0]); k++) {
        rb->snprintf(path, sizeof path, "%s%s", dir, art_names[k]);
        struct bitmap *bm = &art_bm[slot];
        bm->width = ART_PX; bm->height = ART_PX;
        bm->format = FORMAT_NATIVE;
        bm->data = (unsigned char *)art_data[slot];
        const char *ext = rb->strrchr(art_names[k], '.');
        bool jpg = ext && (rb->strcasecmp(ext, ".jpg") == 0 ||
                           rb->strcasecmp(ext, ".jpeg") == 0);
        int ret;
        if (jpg)
            ret = rb->read_jpeg_file(path, bm, sizeof art_data[slot], fmt, NULL);
        else
            ret = rb->read_bmp_file(path, bm, sizeof art_data[slot], fmt, NULL);
        if (ret >= 0 && bm->width > 0 && bm->height > 0)
            return true;
    }
    return false;
}

/* ---- the optional spotlight pages (2026-12-02): your #1 artist and your
 * #1 song, with a cover from the song's own file or its folder ---- */
struct spot {
    struct agg *top;            /* the #1 artist or song */
    struct agg *by;             /* song: its artist */
    struct agg *songs[3];       /* artist: their most played songs */
    int nsongs;
    int share;                  /* % of all plays */
    const fb_data *bm;          /* the cover (NULL = none) */
    int bw, bh;
};

/* the artist a song or album was first heard under (NULL: unknown) */
static struct agg *agg_owner(const struct agg *a)
{
    if (!a || a->owner1 <= 0 || a->owner1 > ag_n)
        return NULL;
    return &ag_items[a->owner1 - 1];
}

/* up to n songs of artist ar, most played first */
static int artist_songs(const struct agg *ar, struct agg **out, int n)
{
    int k = 0;
    AG_EACH(a, K_TRACK) {
        if (a->count <= 0 || agg_owner(a) != ar)
            continue;
        int pos;
        if (k < n)
            pos = k++;
        else if (a->count > out[n - 1]->count)
            pos = n - 1;
        else
            continue;
        out[pos] = a;
        while (pos > 0 && out[pos - 1]->count < out[pos]->count) {
            struct agg *tmp = out[pos - 1];
            out[pos - 1] = out[pos];
            out[pos] = tmp;
            pos--;
        }
    }
    return k;
}

/* a big cover: the JPEG inside the file (MP3 / FLAC / M4A tags), else a cover
 * image in the file's folder. The decode buffer comes from the memory the
 * stats left over (no room: no cover), so small players keep their tables. */
#define BIG_PX  96
#define BIG_BUF (BIG_PX * BIG_PX * sizeof(fb_data) + 24 * 1024)   /* + ART_ROOM; measured: 1000 and 3000 px */
static unsigned char *big_buf;
static struct bitmap big_bm;
#ifdef HAVE_ALBUMART
static struct mp3entry big_id3;
#endif

/* a file's cover, at most px by px, into bm: the JPEG inside the file, else a
 * cover image in its folder. buf (bufsz bytes) takes the picture and the
 * decoder's working room (ART_ROOM on top of the picture). */
#define ART_ROOM (24 * 1024)
static bool art_decode(const char *path, int px, struct bitmap *bm,
                       unsigned char *buf, size_t bufsz)
{
    int fmt = FORMAT_NATIVE | FORMAT_RESIZE | FORMAT_KEEP_ASPECT;
#ifdef HAVE_ALBUMART
    int fd = rb->open(path, O_RDONLY);
    if (fd >= 0) {
        bool ok = false;
        rb->memset(&big_id3, 0, sizeof big_id3);
        if (rb->get_metadata(&big_id3, fd, path) && big_id3.has_embedded_albumart
            && (big_id3.albumart.type & AA_CLEAR_FLAGS_MASK) == AA_TYPE_JPG
            && !(big_id3.albumart.type & (AA_FLAG_ID3_UNSYNC | AA_FLAG_VORBIS_BASE64))
            && rb->lseek(fd, big_id3.albumart.pos, SEEK_SET) == big_id3.albumart.pos) {
            bm->width = px;
            bm->height = px;
            bm->format = FORMAT_NATIVE;
            bm->data = buf;
            int ret = rb->read_jpeg_fd(fd, bm, bufsz, fmt, NULL);
            ok = ret >= 0 && bm->width > 0 && bm->height > 0;
        }
        rb->close(fd);
        if (ok)
            return true;
    }
#endif
    char dir[MAX_PATH], img[MAX_PATH + 16];
    rb->strlcpy(dir, path, sizeof dir);
    char *slash = rb->strrchr(dir, '/');
    if (!slash)
        return false;
    slash[1] = '\0';
    for (unsigned k = 0; k < sizeof(art_names) / sizeof(art_names[0]); k++) {
        rb->snprintf(img, sizeof img, "%s%s", dir, art_names[k]);
        bm->width = px;
        bm->height = px;
        bm->format = FORMAT_NATIVE;
        bm->data = buf;
        const char *ext = rb->strrchr(art_names[k], '.');
        bool jpg = ext && (!rb->strcasecmp(ext, ".jpg") || !rb->strcasecmp(ext, ".jpeg"));
        int ret = jpg ? rb->read_jpeg_file(img, bm, bufsz, fmt, NULL)
                      : rb->read_bmp_file(img, bm, bufsz, fmt, NULL);
        if (ret >= 0 && bm->width > 0 && bm->height > 0)
            return true;
    }
    return false;
}

static bool big_art(const char *path)
{
    return big_buf && art_decode(path, BIG_PX, &big_bm, big_buf, BIG_BUF);
}

/* Top albums' thumbnails for the albums shown: decoded once per crunch, with
 * working room borrowed for the moment (none to borrow: a folder's .bmp
 * cover still fits as it is) */
#define THUMB_N 5
static unsigned thumb_gen;
static const struct agg *thumb_for[THUMB_N];
static bool thumb_ok[THUMB_N];

static void __attribute__((unused)) album_thumbs(struct agg *const *list, int n,
                                                 const struct bitmap **covers,
                                                 unsigned bar)
{
    bool same = thumb_gen == crunch_gen;
    for (int i = 0; i < THUMB_N; i++)
        if (thumb_for[i] != (i < n ? list[i] : NULL))
            same = false;
    if (!same) {
        thumb_gen = crunch_gen;
        static char path[MAX_PATH];
        size_t mark = abuf_used;
        size_t sz = ART_PX * ART_PX * sizeof(fb_data) + ART_ROOM;
        unsigned char *buf = aalloc(sz);
        bar_start();
        for (int i = 0; i < THUMB_N; i++) {
            if (bar && i)
                bar_step((uint32_t)i, THUMB_N, bar);
            thumb_for[i] = i < n ? list[i] : NULL;
            thumb_ok[i] = false;
            if (i >= n || !agg_path(list[i], path, sizeof path))
                continue;
            struct bitmap bm;
            if (buf && art_decode(path, ART_PX, &bm, buf, sz)) {
                rb->memcpy(art_data[i], bm.data,
                           (size_t)bm.width * bm.height * sizeof(fb_data));
                art_bm[i] = bm;
                art_bm[i].data = (unsigned char *)art_data[i];
                thumb_ok[i] = true;
            } else if (!buf) {
                char *s = rb->strrchr(path, '/');
                if (s) {
                    s[1] = '\0';
                    thumb_ok[i] = load_cover(path, i);
                }
            }
        }
        abuf_used = mark;
    }
    for (int i = 0; i < n && i < THUMB_N; i++)
        covers[i] = thumb_ok[i] ? &art_bm[i] : NULL;
}

/* the two pages' covers, decoded once per crunch (0 = the artist page: their
 * top song; 1 = the top song) */
static unsigned spot_gen;
static fb_data *spot_px[2];                  /* in the work buffer, per crunch */
static int spot_w[2], spot_h[2];             /* 0 = no cover */

static void spot_covers(unsigned bar)
{
    if (spot_gen == crunch_gen)
        return;
    spot_gen = crunch_gen;
    static char path[MAX_PATH];
    struct agg *cov[2] = { NULL, NULL }, *a1[1];
    spot_w[0] = spot_w[1] = spot_h[0] = spot_h[1] = 0;
    /* the two covers stay for this crunch; the decode buffer only for now */
    fb_data *px = aalloc(2 * BIG_PX * BIG_PX * sizeof(fb_data));
    if (!px)
        return;
    spot_px[0] = px;
    spot_px[1] = px + BIG_PX * BIG_PX;
    size_t mark = abuf_used;
    big_buf = aalloc(BIG_BUF);
    if (!big_buf)
        return;
    if (top_n(&t_artist, a1, 1, TOP_PLAYS) == 1)
        artist_songs(a1[0], &cov[0], 1);
    if (top_n(&t_track, a1, 1, TOP_PLAYS) == 1)
        cov[1] = a1[0];
    bar_start();
    for (int k = 0; k < 2; k++) {
        if (bar && k)
            bar_step(1, 2, bar);
        if (k == 1 && cov[1] == cov[0]) {        /* the same song: same cover */
            spot_w[1] = spot_w[0];
            spot_h[1] = spot_h[0];
            rb->memcpy(spot_px[1], spot_px[0], BIG_PX * BIG_PX * sizeof(fb_data));
            break;
        }
        if (agg_path(cov[k], path, sizeof path) && big_art(path)) {
            spot_w[k] = big_bm.width;
            spot_h[k] = big_bm.height;
            rb->memcpy(spot_px[k], big_bm.data,
                       (size_t)spot_w[k] * spot_h[k] * sizeof(fb_data));
        }
    }
    abuf_used = mark;                        /* the decode buffer is free again */
    big_buf = NULL;
}

static void spot_data(bool song, struct spot *s, unsigned bar)
{
    rb->memset(s, 0, sizeof *s);
    struct agg *a1[1];
    if (top_n(song ? &t_track : &t_artist, a1, 1, TOP_PLAYS) != 1)
        return;
    s->top = a1[0];
    s->share = total_plays ? (int)((long)s->top->count * 100 / total_plays) : 0;
    if (song)
        s->by = agg_owner(s->top);
    else
        s->nsongs = artist_songs(s->top, s->songs, 3);
    spot_covers(bar);
    int k = song ? 1 : 0;
    if (spot_w[k] > 0) {
        s->bm = spot_px[k];
        s->bw = spot_w[k];
        s->bh = spot_h[k];
    }
}

static void spot_hours(unsigned secs, char *b, int sz)
{
    char n[16];
    if (secs >= 7200) {
        commafmt(secs / 3600, n, sizeof n);
        rb->snprintf(b, sz, "%s hours", n);
    } else {
        commafmt(secs / 60, n, sizeof n);
        rb->snprintf(b, sz, "%s minutes", n);
    }
}

static void spot_put(int x, int y, const char *s, unsigned col)
{
    rb->lcd_setfont(body_font);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_set_foreground(col);
    rb->lcd_putsxy(x, y, s);
}

/* the Classic look */
static int draw_spotlight(const struct theme *th, int idx, int dir)
{
    bool song = idx == CARD_TOPSONG;
    struct spot s;
    spot_data(song, &s, th->accent);
    fill_gradient(th);
    kicker(22, song ? "YOUR TOP SONG" : "YOUR TOP ARTIST", th->accent);
    accent_underline(th, 43);
    if (!s.top) {
        center_text(112, "No plays logged yet", COL_TEXT_LIGHT);
        page_dots(idx, th);
        present_card(dir);
        return 0;
    }
    int x = 16, y = 56;
    if (s.bm) {
        rb->lcd_set_drawmode(DRMODE_SOLID);
        rb->lcd_bitmap(s.bm, 16 + (BIG_PX - s.bw) / 2, 56 + (BIG_PX - s.bh) / 2, s.bw, s.bh);
        x = 16 + BIG_PX + 12;
    }
    char f[64], b[64], n1[16];
    int w = SCREEN_W - 16 - x;
    fit_text(agg_name(s.top), w, f, sizeof f);
    spot_put(x, y, f, COL_TEXT_LIGHT);
    y += 20;
    if (song && s.by) {
        fit_text(agg_name(s.by), w, f, sizeof f);
        spot_put(x, y, f, th->accent);
        y += 20;
    }
    commafmt(s.top->count, n1, sizeof n1);
    rb->snprintf(b, sizeof b, "%s plays", n1);
    spot_put(x, y, b, COL_TEXT_LIGHT);
    y += 18;
    rb->snprintf(b, sizeof b, "%d%% of all plays", s.share);
    spot_put(x, y, b, COL_TEXT_DIM);
    y += 18;
    spot_hours(s.top->seconds, b, sizeof b);
    spot_put(x, y, b, COL_TEXT_DIM);
    for (int i = 0; i < s.nsongs; i++) {
        int yy = 56 + BIG_PX + 12 + i * 18, cw, ch;
        commafmt(s.songs[i]->count, n1, sizeof n1);
        rb->lcd_setfont(body_font);
        rb->lcd_getstringsize(n1, &cw, &ch);
        rb->snprintf(b, sizeof b, "%d", i + 1);
        spot_put(16, yy, b, th->accent);
        fit_text(agg_name(s.songs[i]), SCREEN_W - 16 - cw - 10 - 34, f, sizeof f);
        spot_put(34, yy, f, COL_TEXT_LIGHT);
        spot_put(SCREEN_W - 16 - cw, yy, n1, COL_TEXT_DIM);
    }
    page_dots(idx, th);
    present_card(dir);
    return 0;
}

/* Settings > Favourites playlist: your most played songs, from their files,
 * in your playlist folder. Only "Spun favourites[ YEAR].m3u8" is written. */
#define FAV_N 100
static void fav_playlist(void)
{
    static struct agg *top[FAV_N];
    static char fp[MAX_PATH];
    int n = top_n(&t_track, top, FAV_N, TOP_PLAYS);
    if (n <= 0) {
        rb->splash(HZ, "No plays logged yet");
        return;
    }
    rb->splash(0, "Saving playlist...");
    char dir[MAX_PATH], name[48], out[MAX_PATH + 48];
    const char *cat = (const char *)rb->global_settings->playlist_catalog_dir;
    rb->strlcpy(dir, (cat && cat[0]) ? cat : "/Playlists", sizeof dir);
    int dl = rb->strlen(dir);
    if (dl > 1 && dir[dl - 1] == '/')
        dir[dl - 1] = '\0';
    rb->mkdir(dir);
    if (filter_year)
        rb->snprintf(name, sizeof name, "Spun favourites %d.m3u8", filter_year);
    else
        rb->strlcpy(name, "Spun favourites.m3u8", sizeof name);
    rb->snprintf(out, sizeof out, "%s/%s", dir, name);
    int fd = rb->open(out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        rb->splash(HZ * 2, "Could not save the playlist");
        return;
    }
    int written = 0;
    for (int i = 0; i < n; i++) {
        if (!agg_path(top[i], fp, sizeof fp) || !rb->file_exists(fp))
            continue;
        rb->fdprintf(fd, "%s\n", fp);
        written++;
    }
    rb->close(fd);
    rb->splashf(HZ * 2, "%d %s saved as %s", written, written == 1 ? "song" : "songs", name);
}

/* Year vs year, the Classic look */
static void cmp_right(int xr, int y, const char *s, unsigned col)
{
    int w, h;
    rb->lcd_setfont(body_font);
    rb->lcd_getstringsize(s, &w, &h);
    spot_put(xr - w, y, s, col);
}

static int draw_compare(const struct theme *th, int idx, int dir)
{
    cmp_compute(th->accent);
    const struct ystat *a = cmp_prev, *b = cmp_cur;
    char k[32], v1[16], v2[16], pc[16], f[64];
    fill_gradient(th);
    rb->snprintf(k, sizeof k, "%d VS %d", b->year, a->year);
    kicker(22, k, th->accent);
    accent_underline(th, 43);
    rb->snprintf(v1, sizeof v1, "%d", a->year);
    rb->snprintf(v2, sizeof v2, "%d", b->year);
    cmp_right(176, 54, v1, COL_TEXT_DIM);
    cmp_right(250, 54, v2, COL_TEXT_DIM);
    static const char *lab[3] = { "Minutes", "Plays", "Songs" };
    long va[3] = { a->secs / 60, a->plays, a->songs };
    long vb[3] = { b->secs / 60, b->plays, b->songs };
    int rows = cmp_slots ? 3 : 2;           /* no tables: no song counts */
    for (int i = 0; i < rows; i++) {
        int y = 74 + i * 20;
        spot_put(16, y, lab[i], th->accent);
        commafmt(va[i], v1, sizeof v1);
        commafmt(vb[i], v2, sizeof v2);
        if (i == 2) {
            cmp_plus(a, v1, sizeof v1);
            cmp_plus(b, v2, sizeof v2);
        }
        cmp_right(176, y, v1, COL_TEXT_LIGHT);
        cmp_right(250, y, v2, COL_TEXT_LIGHT);
        cmp_pct(va[i], vb[i], pc, sizeof pc);
        cmp_right(SCREEN_W - 16, y, pc, COL_TEXT_DIM);
    }
    static const char *nlab[2] = { "Top artist", "Top song" };
    const char *na[2] = { a->best_art, a->best_song };
    const char *nb[2] = { b->best_art, b->best_song };
    for (int i = 0; cmp_slots && i < 2; i++) {
        int y = 140 + i * 40;
        spot_put(16, y, nlab[i], th->accent);
        rb->snprintf(v1, sizeof v1, "%d", a->year);
        spot_put(16, y + 17, v1, COL_TEXT_DIM);
        fit_text(na[i], 100, f, sizeof f);
        spot_put(54, y + 17, f, COL_TEXT_LIGHT);
        rb->snprintf(v2, sizeof v2, "%d", b->year);
        spot_put(164, y + 17, v2, COL_TEXT_DIM);
        fit_text(nb[i], 100, f, sizeof f);
        spot_put(202, y + 17, f, COL_TEXT_LIGHT);
    }
    page_dots(idx, th);
    present_card(dir);
    return 0;
}

/* one row of a top-N list; if `cover` is set it replaces the rank badge */
static void list_row(const struct theme *th, int y, int rank, const char *name,
                     int value, int maxval, int barfrac, const struct bitmap *cover)
{
    if (cover) {
        int cwd = cover->width, chd = cover->height;
        int ix = 10 + (ART_PX - cwd) / 2, iy = y + 1 + (ART_PX - chd) / 2;
        rb->lcd_set_drawmode(DRMODE_SOLID);
        rb->lcd_bitmap((const fb_data *)cover->data, ix, iy, cwd, chd);
    } else {
        int bx = 26, by = y + 12, br = 12;
        draw_disc(th, bx, by, br, th->accent, 256);
        char num[8]; rb->snprintf(num, sizeof num, "%d", rank);
        int w, h;
        rb->lcd_setfont(body_font);
        rb->lcd_set_drawmode(DRMODE_FG);
        rb->lcd_getstringsize(num, &w, &h);
        rb->lcd_set_foreground(th->bg1);
        rb->lcd_putsxy(bx - w/2, by - h/2, num);
    }

    int w, h;
    rb->lcd_setfont(body_font);
    rb->lcd_set_drawmode(DRMODE_FG);

    char vb[16]; commafmt(value, vb, sizeof vb);
    rb->lcd_getstringsize(vb, &w, &h);
    int valx = SCREEN_W - 14 - w;
    rb->lcd_set_foreground(th->accent);
    rb->lcd_putsxy(valx, y + 1, vb);

    char nb[48];
    fit_text(name, valx - 48 - 8, nb, sizeof nb);
    rb->lcd_set_foreground(COL_TEXT_LIGHT);
    rb->lcd_putsxy(48, y + 1, nb);

    int barx = 48, bary = y + 21, barw_full = valx - 8 - barx;
    int bw = maxval ? (int)((long)barw_full * value / maxval) : 0;
    bw = bw * barfrac / 256;
    if (bw >= 4)
        draw_capsule(th, barx + 2, bary, barx + bw - 2, bary, 2,
                     blend565(grad_at(th, bary), th->accent, 210));
}

static int draw_top_list(const struct theme *th, struct htable *t,
                         const char *kick, int mode, int idx, int dir,
                         bool with_art, const char *empty)
{
    /* the list and its covers first: decoding covers can take a moment on a
     * slow player, and its progress bar belongs on the page still up */
    struct agg *list[5];
    int n = top_n(t, list, 5, mode);
    const struct bitmap *covers[5] = { 0 };
    if (with_art)
        album_thumbs(list, n, covers, th->accent);

    fill_gradient(th);
    kicker(22, kick, th->accent);
    accent_underline(th, 43);

    if (n == 0) {
        center_text(112, empty, COL_TEXT_LIGHT);
        page_dots(idx, th);
        present_card(dir);
        return 0;
    }
    int maxv = agg_metric(list[0], mode);
    if (maxv < 1) maxv = 1;

    int y0 = 58, rh = 35;
    page_dots(idx, th);
    present_card(dir);                 /* reveal the full card, then grow rows */

    int base = 8, F = (n - 1) * 2 + base;
    for (int fr = export_mode ? F : 0; fr <= F; fr = anim_next(fr, F, 2)) {
        repaint_band(th, y0 - 2, n * rh + 4);
        for (int i = 0; i < n; i++) {
            int lp = fr - i * 2;
            if (lp <= 0) continue;
            int frac = lp >= base ? 256 : lp * 256 / base;
            int v = agg_metric(list[i], mode);
            list_row(th, y0 + i * rh, i + 1, agg_name(list[i]), v, maxv, frac, covers[i]);
        }
        rb->lcd_update_rect(0, y0 - 2, SCREEN_W, n * rh + 4);
        int btn = rb->button_get_w_tmo(HZ / 60);
        if (nav_button(btn)) {
            repaint_band(th, y0 - 2, n * rh + 4);
            for (int i = 0; i < n; i++) {
                int v = agg_metric(list[i], mode);
                list_row(th, y0 + i * rh, i + 1, agg_name(list[i]), v, maxv, 256, covers[i]);
            }
            rb->lcd_update_rect(0, y0 - 2, SCREEN_W, n * rh + 4);
            return btn;
        }
    }
    return 0;
}

/* longest run of consecutive listening days (shown on the year card) */
static int longest_streak(void)
{
    int best = day_n ? 1 : 0;
    for (int i = 0; i < day_n; i++) {
        int len = 1; long cur = days[i].day;
        for (;;) {
            bool found = false;
            for (int j = 0; j < day_n; j++)
                if (days[j].day == cur + 1) { found = true; break; }
            if (!found) break;
            cur++; len++;
        }
        if (len > best) best = len;
    }
    return best;
}

/* elapsed days of display_year (0 if it hasn't started, full length if over).
 * Rockbox's tm_yday comes from a month*30 approximation that runs up to two
 * days fast, so derive the day-of-year exactly from the civil date instead. */
static int year_elapsed_days(void)
{
    struct tm *now = rb->get_time();
    int nowy = now ? now->tm_year + 1900 : 0;
    long ylen = days_from_civil(display_year + 1, 1, 1)
              - days_from_civil(display_year, 1, 1);
    if (nowy > display_year) return (int)ylen;
    if (nowy < display_year) return 0;
    return (int)(days_from_civil(nowy, now->tm_mon + 1, now->tm_mday)
                 - days_from_civil(nowy, 1, 1)) + 1;
}

static int year_cur_week(void)
{
    if (!display_year)          /* no year: sentinel day0 would overflow */
        return -1;
    int doy = year_elapsed_days();
    if (doy <= 0) return -1;
    /* offset of Jan 1 within its Mon-aligned week (0 if the year starts
     * on a Monday, up to 6) shifts every day-of-year to a bar index */
    int off = (int)(days_from_civil(display_year, 1, 1) - display_day0);
    int w = (off + doy - 1) / 7;
    if (w < 0) return -1;
    return w >= n_weeks ? n_weeks - 1 : w;
}

/* the week bar: gold pill = superweek, tinted pill+sparkle = ultraweek and
 * up (violet/ember/white as the tiers climb, hyper+ adds a second sparkle),
 * green = active, dim = quiet/future; cursor >= 0 draws a white selection
 * frame around that week */
static void draw_week_bar(const struct theme *th, int cursor)
{
    int cur_week = year_cur_week();
    repaint_band(th, WB_Y - 6, WB_H + 12);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    for (int i = 0; i < n_weeks; i++) {
        int x = WB_X + i * WB_PITCH;
        int t = week_tier(week_secs[i]);
        if (t >= 2) {
            /* diamond pill with a sparkle: the device never left the hands */
            int cx = x + WB_SEGW/2;
            draw_capsule(th, cx, WB_Y - 3, cx, WB_Y + WB_H + 2, 2, tier_col[t]);
            draw_capsule(th, cx, WB_Y, cx, WB_Y + WB_H - 1, 1, tier_hi[t]);
            rb->lcd_set_drawmode(DRMODE_SOLID);
            rb->lcd_set_foreground(LCD_RGBPACK(255,255,255));
            rb->lcd_drawpixel(cx + 2, WB_Y - 5);
            rb->lcd_drawpixel(cx + 1, WB_Y - 6);
            rb->lcd_drawpixel(cx + 3, WB_Y - 6);
            rb->lcd_drawpixel(cx + 2, WB_Y - 7);
            if (t >= 3) {
                rb->lcd_drawpixel(cx - 2, WB_Y + WB_H + 3);
                rb->lcd_drawpixel(cx - 3, WB_Y + WB_H + 4);
                rb->lcd_drawpixel(cx - 1, WB_Y + WB_H + 4);
                rb->lcd_drawpixel(cx - 2, WB_Y + WB_H + 5);
            }
        } else if (week_secs[i] >= SUPER_WEEK_SECS) {
            int cx = x + WB_SEGW/2;
            draw_capsule(th, cx, WB_Y - 2, cx, WB_Y + WB_H + 1, 2, COL_GOLD);
            draw_capsule(th, cx, WB_Y + 1, cx, WB_Y + WB_H - 2, 1, COL_GOLD_HI);
            rb->lcd_set_drawmode(DRMODE_SOLID);
        } else {
            unsigned c;
            if (week_secs[i] >= WEEK_ACTIVE_SECS)
                c = th->accent;
            else if (cur_week >= 0 && i <= cur_week)
                c = blend565(grad_at(th, WB_Y), LCD_RGBPACK(255,255,255), 60);
            else
                c = blend565(grad_at(th, WB_Y), LCD_RGBPACK(255,255,255), 22);
            rb->lcd_set_foreground(c);
            rb->lcd_fillrect(x, WB_Y, WB_SEGW, WB_H);
        }
        if (i == cursor) {
            rb->lcd_set_foreground(LCD_RGBPACK(255,255,255));
            rb->lcd_drawrect(x - 2, WB_Y - 5, WB_SEGW + 4, WB_H + 10);
        }
    }
}

/* "Jun 22 - Jun 28" for a week of display_year (partial first/last weeks
 * clamp to Jan 1 / Dec 31 - the data holds only this year's days anyway) */
static void week_range(int wi, char *out, size_t sz)
{
    int y1, m1, d1, y2, m2, d2;
    long s = display_day0 + (long)wi * 7;
    long e = s + 6;
    long jan1 = days_from_civil(display_year, 1, 1);
    long last = days_from_civil(display_year + 1, 1, 1) - 1;
    if (s < jan1) s = jan1;
    if (e > last) e = last;
    civil_from_days(s, &y1, &m1, &d1);
    civil_from_days(e, &y2, &m2, &d2);
    rb->snprintf(out, sz, "%s %d - %s %d", month_abbr[m1], d1, month_abbr[m2], d2);
}

/* ---- per-week drill-down: re-scan the log for one week's recap ---- */
struct week_info {
    long plays, skips, mins;
    char top_artist[NAME_MAX_LEN], top_track[NAME_MAX_LEN];
    int  top_artist_n, top_track_n;
};

#define WK_SLOTS 48
struct wk_named { char name[NAME_MAX_LEN]; int c; };
static struct wk_named wk_art[WK_SLOTS], wk_trk[WK_SLOTS];
static int wk_art_n, wk_trk_n;

static void wk_add(struct wk_named *arr, int *n, const char *name)
{
    for (int i = 0; i < *n; i++)
        if (rb->strcmp(arr[i].name, name) == 0) { arr[i].c++; return; }
    if (*n < WK_SLOTS) {
        rb->strlcpy(arr[*n].name, name, NAME_MAX_LEN);
        arr[*n].c = 1;
        (*n)++;
    }
}

static void week_scan(int wi, struct week_info *w)
{
    rb->memset(w, 0, sizeof(*w));
    wk_art_n = wk_trk_n = 0;
    long d_lo = display_day0 + (long)wi * 7, d_hi = d_lo + 7;
    unsigned long secs = 0;
    unsigned long tm_sv_ts = tm_prev_ts;       /* own pass over the log */
    unsigned tm_sv_c = tm_carry_ms;
    tm_reset();

    bool scrob = src_scrob;
    if (scrob ? !lrd_open(LOG_PATH) : !lrd_open_playback())
        return;
    if (!scrob)
        pardons_load();

    char line[640];
    char *f[8];
    while (lrd_line(line, sizeof(line))) {
        if (line[0] == '#' || line[0] == '\0')
            continue;
        unsigned long ts;
        unsigned psecs;
        bool listened;
        bool timeonly = false;
        char artist[NAME_MAX_LEN], title[NAME_MAX_LEN];

        if (scrob) {
            if (split_tabs(line, f, 8) < 7) continue;
            ts = parse_ul(f[6]);
            listened = (f[5][0] == 'L' || f[5][0] == 'l');
            psecs = (unsigned)parse_ul(f[4]);
            rb->strlcpy(artist, f[0][0] ? f[0] : "(unknown)", NAME_MAX_LEN);
            rb->strlcpy(title,  f[2][0] ? f[2] : "(unknown)", NAME_MAX_LEN);
        } else {
            char *p = line;
            ts = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            unsigned long el_ms = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            unsigned long len_ms = parse_ul(p);
            if (!(p = next_colon(p))) continue;
            if (p[0] == '\0') continue;
            char walbum[NAME_MAX_LEN];
            resolve_meta(p, artist, title, walbum);
            listened = (len_ms == 0) || (el_ms * 2 >= len_ms) || (el_ms >= 240000UL);
            psecs = tm_credit(ts, ts >= MIN_VALID_TS, el_ms);
            if (!listened && (el_ms < 5000 || pardoned(ts, p)))
                timeonly = true;   /* tap / pardon: its time, not a skip */
        }

        if (ts < MIN_VALID_TS) continue;
        /* same year scope as the main parse, or the partial first/last week
         * of the bar would count plays the week bar itself excluded */
        if (filter_year && year_of_ts(ts) != filter_year) continue;
        long d = (long)(ts / 86400UL);
        if (d < d_lo || d >= d_hi) continue;

        if (listened) {
            w->plays++;
            secs += psecs;
            wk_add(wk_art, &wk_art_n, artist);
            wk_add(wk_trk, &wk_trk_n, title);
        } else {
            if (!scrob)
                secs += psecs;   /* a scrobbler skip has no heard time */
            if (!timeonly)
                w->skips++;
        }
    }
    lrd_close();
    tm_prev_ts = tm_sv_ts;
    tm_carry_ms = tm_sv_c;
    w->mins = secs / 60;

    int bi = -1;
    for (int i = 0; i < wk_art_n; i++)
        if (bi < 0 || wk_art[i].c > wk_art[bi].c) bi = i;
    if (bi >= 0) {
        rb->strlcpy(w->top_artist, wk_art[bi].name, NAME_MAX_LEN);
        w->top_artist_n = wk_art[bi].c;
    }
    bi = -1;
    for (int i = 0; i < wk_trk_n; i++)
        if (bi < 0 || wk_trk[i].c > wk_trk[bi].c) bi = i;
    if (bi >= 0) {
        rb->strlcpy(w->top_track, wk_trk[bi].name, NAME_MAX_LEN);
        w->top_track_n = wk_trk[bi].c;
    }
}

/* full-screen recap for one week (Spotify listening-stats style) */
static int draw_week_card(int wi, int dir)
{
    const struct theme *th = &themes[CARD_YEAR];
    struct week_info w;
    week_scan(wi, &w);
    int tier = week_tier(week_secs[wi]);
    char buf2[80], rng[40];

    fill_gradient(th);
    rb->snprintf(buf2, sizeof buf2, "WEEK %d", wi + 1);
    kicker(22, buf2, tier ? tier_col[tier] : th->accent);
    accent_underline(th, 43);
    week_range(wi, rng, sizeof rng);
    center_text(50, rng, COL_TEXT_DIM);

    if (w.plays == 0) {
        center_text(112, "nothing logged this week", COL_TEXT_LIGHT);
        center_text(214, "spin for other weeks - MENU: back", COL_TEXT_DIM);
        present_card(dir);
        return 0;
    }

    int cw = 30, ch = 46, sw = 8;
    hero_band_y = 70; hero_band_h = ch + sw + 6;
    center_text(132, "minutes this week", th->accent);

    rb->snprintf(buf2, sizeof buf2, "top artist: %s", w.top_artist);
    { char fb[64]; fit_text(buf2, SCREEN_W - 24, fb, sizeof fb);
      center_text(154, fb, COL_TEXT_LIGHT); }
    rb->snprintf(buf2, sizeof buf2, "top song: %s", w.top_track);
    { char fb[64]; fit_text(buf2, SCREEN_W - 24, fb, sizeof fb);
      center_text(174, fb, COL_TEXT_LIGHT); }
    rb->snprintf(buf2, sizeof buf2, "%ld plays  -  %ld skips", w.plays, w.skips);
    center_text(194, buf2, COL_TEXT_DIM);

    if (tier) {
        static const char * const tag[] = { NULL,
            "SUPERWEEK - a full day of music",
            "ULTRAWEEK - it never left your hands",
            "HYPERWEEK - it plays in your sleep",
            "GIGAWEEK - when did it even charge?",
            "OMEGAWEEK - silence is a myth" };
        center_text(216, tag[tier], tier_col[tier]);
    } else
        center_text(216, "spin for other weeks - MENU: back", COL_TEXT_DIM);

    present_card(dir);
    return animate_count(th, SCREEN_W/2, hero_band_y, cw, ch, sw, w.mins);
}

#include "spun_look.h"

static int draw_card_body(int idx, int dir)
{
#ifdef SPUN_LOOKS
    {   /* Bold / Poster draw the page if they can; else it's Classic */
        int lr = 0;
        if (look_page(idx, dir, &lr))
            return lr;
    }
#endif
    const struct theme *th = &themes[idx];
    char buf[40], buf2[64];
    int ret = 0;

    /* default hero geometry */
    int cw = 34, ch = 56, sw = 10;
    hero_band_y = 74; hero_band_h = ch + sw + 6;

    switch (idx) {
    case CARD_INTRO: {
        fill_gradient(th);
        draw_disc(th, 40, 50, 46, LCD_RGBPACK(255,255,255), 26);
        draw_disc(th, 290, 210, 60, LCD_RGBPACK(255,255,255), 22);
        kicker(34, "MY YEAR IN MUSIC", th->accent);
        if (ts_max) {
            int y, m, d;
            civil_from_days(ts_max / 86400, &y, &m, &d);
            rb->snprintf(buf, sizeof buf, "%d", y);
            draw_number(th, SCREEN_W/2, 78, buf, 38, 64, 11);
        }
        if (cheat_rigged())
            center_text2(154, "Your Year, ", COL_TEXT_LIGHT,
                              "Rigged", COL_CHEAT);
        else
            center_text(154, "Your Year, Spun", COL_TEXT_LIGHT);
        if (ts_min) {
            int y1,m1,d1,y2,m2,d2;
            civil_from_days(ts_min / 86400, &y1, &m1, &d1);
            civil_from_days(ts_max / 86400, &y2, &m2, &d2);
            if (y1 != y2)
                rb->snprintf(buf2, sizeof buf2, "%s %d %d  -  %s %d %d",
                             month_abbr[m1], d1, y1, month_abbr[m2], d2, y2);
            else
                rb->snprintf(buf2, sizeof buf2, "%s %d  -  %s %d %d",
                             month_abbr[m1], d1, month_abbr[m2], d2, y2);
            center_text(178, buf2, COL_TEXT_DIM);
        }
        center_text(208, "spin to begin  >", th->accent);
        break;
    }
    case CARD_MINUTES: {
        fill_gradient(th);
        kicker(22, "YOU LISTENED FOR", th->accent);
        accent_underline(th, 43);
        long mins = total_seconds / 60;
        center_text(150, "minutes", th->accent);
        long hrs = mins / 60;
        rb->snprintf(buf2, sizeof buf2, "about %ld hours with your music", hrs);
        center_text(180, buf2, COL_TEXT_DIM);
        page_dots(idx, th);
        present_card(dir);
        return animate_count(th, SCREEN_W/2, hero_band_y, cw, ch, sw, mins);
    }
    case CARD_PLAYS: { /* plays / unique */
        fill_gradient(th);
        kicker(22, "TRACKS PLAYED", th->accent);
        accent_underline(th, 43);
        rb->snprintf(buf2, sizeof buf2, "%d different songs", unique_tracks);
        center_text(150, buf2, th->accent);
        center_text(180, "every one of them, a choice", COL_TEXT_DIM);
        page_dots(idx, th);
        present_card(dir);
        return animate_count(th, SCREEN_W/2, hero_band_y, cw, ch, sw, total_plays);
    }
    case CARD_TOPARTIST:
    case CARD_TOPSONG:
        return draw_spotlight(th, idx, dir);
    case CARD_COMPARE:
        return draw_compare(th, idx, dir);
    case CARD_ARTISTS:
        return draw_top_list(th, &t_artist, "TOP ARTISTS", TOP_PLAYS, idx, dir,
                             false, "No plays logged yet");
    case CARD_SONGS:
        return draw_top_list(th, &t_track, "TOP SONGS", TOP_PLAYS, idx, dir,
                             false, "No plays logged yet");
    case CARD_ALBUMS:
        return draw_top_list(th, &t_album, "TOP ALBUMS", TOP_PLAYS, idx, dir,
                             true, "No plays logged yet");
    case CARD_LOYAL:
        return draw_top_list(th, &t_track, "NEVER SKIPPED", TOP_LOYAL, idx, dir,
                             false, "You skip everything?!");
    case CARD_REDIS:
        return draw_top_list(th, &t_track, "REMEMBER THESE?", TOP_REDIS, idx, dir,
                             false, "No forgotten favourites yet");
    case CARD_NIGHT: { /* the 3am club */
        fill_gradient(th);
        kicker(22, "THE 3AM CLUB", th->accent);
        accent_underline(th, 43);
        long night_plays = 0;
        for (int i = 0; i < 5; i++) night_plays += hour_hist[i];
        if (night_plays == 0) {
            center_text(112, "Your nights are quiet. Respect.", COL_TEXT_LIGHT);
            break;
        }
        center_text(150, "plays between midnight and 5am", th->accent);
        struct agg *na[1];
        if (top_n(&t_artist, na, 1, TOP_NIGHT) == 1) {
            char fb[64];
            rb->snprintf(buf2, sizeof buf2, "usually %s", agg_name(na[0]));
            fit_text(buf2, SCREEN_W - 24, fb, sizeof fb);
            center_text(178, fb, COL_TEXT_LIGHT);
        }
        if (top_n(&t_track, na, 1, TOP_NIGHT) == 1) {
            char fb[64];
            rb->snprintf(buf2, sizeof buf2, "on repeat: %s", agg_name(na[0]));
            fit_text(buf2, SCREEN_W - 24, fb, sizeof fb);
            center_text(198, fb, COL_TEXT_DIM);
        }
        page_dots(idx, th);
        present_card(dir);
        return animate_count(th, SCREEN_W/2, hero_band_y, cw, ch, sw, night_plays);
    }
    case CARD_CLOCK: { /* listening clock */
        fill_gradient(th);
        kicker(22, "YOUR LISTENING CLOCK", th->accent);
        accent_underline(th, 43);
        int peak = 0;
        for (int i = 1; i < 24; i++) if (hour_hist[i] > hour_hist[peak]) peak = i;
        int maxv = 1;
        for (int i = 0; i < 24; i++) if (hour_hist[i] > maxv) maxv = hour_hist[i];
        int bx = 16, bw = (SCREEN_W - 32) / 24, base = 178, maxh = 100;
        rb->snprintf(buf2, sizeof buf2, "you peak around %02d:00", peak);
        center_text(208, buf2, th->accent);
        page_dots(idx, th);
        present_card(dir);
        int F = 14;
        for (int fr = export_mode ? F : 0; fr <= F; fr = anim_next(fr, F, 2)) {
            int frac = fr * 256 / F;
            repaint_band(th, base - maxh - 2, maxh + 22);
            for (int i = 0; i < 24; i++) {
                int hh = (hour_hist[i] * maxh) / maxv;
                hh = hh * frac / 256;
                unsigned c = (i == peak) ? th->num1
                                         : blend565(grad_at(th, base), LCD_RGBPACK(255,255,255), 90);
                if (hh > 0) {
                    rb->lcd_set_drawmode(DRMODE_SOLID);
                    rb->lcd_set_foreground(c);
                    rb->lcd_fillrect(bx + i*bw, base - hh, bw - 1, hh);
                }
            }
            rb->lcd_set_drawmode(DRMODE_FG);
            rb->lcd_set_foreground(COL_TEXT_DIM);
            rb->lcd_putsxy(bx, base + 4, "0");
            rb->lcd_putsxy(bx + 12*bw - 4, base + 4, "12");
            rb->lcd_putsxy(bx + 23*bw - 8, base + 4, "23");
            rb->lcd_update_rect(0, base - maxh - 2, SCREEN_W, maxh + 22);
            int btn = rb->button_get_w_tmo(HZ / 60);
            if (nav_button(btn)) { ret = btn; break; }
        }
        return ret;
    }
    case CARD_SKIPS: {
        fill_gradient(th);
        kicker(22, "THE SKIP REPORT", th->accent);
        accent_underline(th, 43);
        long total = total_plays + total_skips;
        int pct = total ? (int)((total_skips * 100) / total) : 0;
        cw = 32; ch = 54; sw = 9;
        int pctsz = 34;
        rb->snprintf(buf, sizeof buf, "%d", pct);
        int numw = number_width(buf, cw, sw);
        int numcx = SCREEN_W/2 - (pctsz + 8)/2;
        int oy = 70;
        center_text(146, "of plays were skips", th->accent);
        struct agg *slist[1];
        if (top_n(&t_track, slist, 1, TOP_SKIPS) == 1) {
            char nb[48];
            center_text(176, "most skipped", COL_TEXT_DIM);
            fit_text(agg_name(slist[0]), SCREEN_W - 24, nb, sizeof nb);
            center_text(196, nb, COL_TEXT_LIGHT);
        }
        page_dots(idx, th);
        present_card(dir);
        int frames = 14;
        for (int fr = export_mode ? frames : 0; fr <= frames; fr = anim_next(fr, frames, 3)) {
            int val = (int)ease_val(pct, fr, frames);
            rb->snprintf(buf, sizeof buf, "%d", val);
            repaint_band(th, oy - 2, ch + sw + 6);
            draw_number(th, numcx, oy, buf, cw, ch, sw);
            draw_percent(th, numcx + numw/2 + 8 + pctsz/2, oy + ch - pctsz/2, pctsz);
            rb->lcd_update_rect(0, oy - 2, SCREEN_W, ch + sw + 6);
            int btn = rb->button_get_w_tmo(HZ / 50);
            if (nav_button(btn)) {
                rb->snprintf(buf, sizeof buf, "%d", pct);
                repaint_band(th, oy - 2, ch + sw + 6);
                draw_number(th, numcx, oy, buf, cw, ch, sw);
                draw_percent(th, numcx + numw/2 + 8 + pctsz/2, oy + ch - pctsz/2, pctsz);
                rb->lcd_update_rect(0, oy - 2, SCREEN_W, ch + sw + 6);
                ret = btn; break;
            }
        }
        return ret;
    }
    case CARD_YEAR: { /* year progress: Mon-aligned week bar + streak */
        fill_gradient(th);
        if (cheat_rigged())
            kicker(22, "YOUR YEAR, ALLEGEDLY", COL_CHEAT);
        else
            kicker(22, "YOUR YEAR SO FAR", th->accent);
        accent_underline(th, 43);

        if (!display_year) {   /* all-time view with an unset clock */
            center_text(104, "no clock, no calendar", COL_TEXT_LIGHT);
            center_text(126, "set the time & date to unlock this page",
                        COL_TEXT_DIM);
            break;
        }

        /* how far through display_year we are (100% for a past year) */
        long ylen = days_from_civil(display_year + 1, 1, 1)
                  - days_from_civil(display_year, 1, 1);
        int doy = year_elapsed_days();
        int pct = (int)((long)doy * 100 / ylen);

        int active = 0;
        for (int i = 0; i < n_weeks; i++)
            if (week_secs[i] >= WEEK_ACTIVE_SECS) active++;

        rb->snprintf(buf2, sizeof buf2, "of %d behind you", display_year);
        center_text(140, buf2, th->accent);

        draw_week_bar(th, -1);

        rb->snprintf(buf2, sizeof buf2, "%d active weeks - press SELECT", active);
        center_text(184, buf2, COL_TEXT_LIGHT);
        rb->snprintf(buf2, sizeof buf2, "longest daily streak: %d days",
                     longest_streak());
        center_text(202, buf2, COL_TEXT_DIM);

        /* animated hero percentage, same treatment as the skip card */
        cw = 32; ch = 54; sw = 9;
        int pctsz = 34;
        rb->snprintf(buf, sizeof buf, "%d", pct);
        int numw = number_width(buf, cw, sw);
        int numcx = SCREEN_W/2 - (pctsz + 8)/2;
        int oy = 64;
        page_dots(idx, th);
        present_card(dir);
        int frames = 14;
        for (int fr = export_mode ? frames : 0; fr <= frames; fr = anim_next(fr, frames, 3)) {
            int val = (int)ease_val(pct, fr, frames);
            rb->snprintf(buf, sizeof buf, "%d", val);
            repaint_band(th, oy - 2, ch + sw + 6);
            draw_number(th, numcx, oy, buf, cw, ch, sw);
            draw_percent(th, numcx + numw/2 + 8 + pctsz/2, oy + ch - pctsz/2, pctsz);
            rb->lcd_update_rect(0, oy - 2, SCREEN_W, ch + sw + 6);
            int btn = rb->button_get_w_tmo(HZ / 50);
            if (nav_button(btn)) {
                rb->snprintf(buf, sizeof buf, "%d", pct);
                repaint_band(th, oy - 2, ch + sw + 6);
                draw_number(th, numcx, oy, buf, cw, ch, sw);
                draw_percent(th, numcx + numw/2 + 8 + pctsz/2, oy + ch - pctsz/2, pctsz);
                rb->lcd_update_rect(0, oy - 2, SCREEN_W, ch + sw + 6);
                ret = btn; break;
            }
        }
        return ret;
    }
    case CARD_HEAT: { /* every day of the year, one cell each */
        fill_gradient(th);
        kicker(22, "EVERY DAY OF IT", th->accent);
        accent_underline(th, 43);

        if (!display_year) {
            center_text(104, "no clock, no calendar", COL_TEXT_LIGHT);
            center_text(126, "set the time & date to unlock this page",
                        COL_TEXT_DIM);
            break;
        }

        /* minutes per calendar day, laid out GitHub-style:
         * columns = Mon-aligned weeks, rows = Mon..Sun */
        static unsigned short grid[N_WEEKS][7];
        rb->memset(grid, 0, sizeof(grid));
        int active = 0;
        unsigned best = 0;
        long best_day = 0;
        for (int i = 0; i < day_n; i++) {
            long rel = days[i].day - display_day0;
            if (rel < 0 || rel >= 7L * n_weeks)
                continue;
            unsigned m = day_shown_secs(&days[i]) / 60;
            if (m > 0xFFFF) m = 0xFFFF;
            grid[rel / 7][rel % 7] = (unsigned short)m;
            active++;
            if (m > best) { best = m; best_day = days[i].day; }
        }

        const int pitch = 5, cell = 4;
        int gx0 = (SCREEN_W - n_weeks * pitch + (pitch - cell)) / 2;
        int gy0 = 78;
        rb->lcd_set_drawmode(DRMODE_SOLID);
        for (int w = 0; w < n_weeks; w++) {
            for (int d = 0; d < 7; d++) {
                int y = gy0 + d * pitch;
                unsigned m = grid[w][d];
                /* GitHub ramp: empty, then four intensities of accent */
                int t = (m == 0) ? 0
                      : (m <  15) ? 70
                      : (m <  60) ? 130
                      : (m < 180) ? 190 : 256;
                unsigned c = (t == 0)
                    ? blend565(grad_at(th, y), LCD_RGBPACK(255,255,255), 22)
                    : blend565(grad_at(th, y), th->accent, t);
                if (m >= 1440)
                    c = COL_FULL_DAY;
                rb->lcd_set_foreground(c);
                rb->lcd_fillrect(gx0 + w * pitch, y, cell, cell);
            }
        }

        rb->snprintf(buf2, sizeof buf2, "%d of %d days had music",
                     active, year_elapsed_days());
        center_text(130, buf2, th->accent);
        if (best) {
            int by, bm, bd;
            civil_from_days(best_day, &by, &bm, &bd);
            rb->snprintf(buf2, sizeof buf2,
                         "best day: %uh %02um on %s %d",
                         best / 60, best % 60, month_abbr[bm], bd);
            center_text(158, buf2, COL_TEXT_LIGHT);
        }
        break;
    }
    case CARD_TYPE: { /* listening personality: 4 axes -> 1 of 16 types */
        fill_gradient(th);
        kicker(22, "YOUR LISTENING TYPE", th->accent);
        accent_underline(th, 43);

        /* axis values, 0..100 */
        int val[4];
        type_axes(val);

        static const struct {
            const char *lo, *hi;   /* pole labels, low / high side       */
            char        lc, hc;    /* pole letters for the 4-letter code */
            int         mid;       /* value >= mid tips to the high pole */
        } axis[4] = {
            { "roamer",   "devotee",   'R', 'D', TYPE_MID_DEVOTEE },
            { "explorer", "repeater",  'E', 'F', TYPE_MID_REPEATER },
            { "sampler",  "committed", 'S', 'C', TYPE_MID_COMMITTED },
            { "daylight", "night owl", 'L', 'N', TYPE_MID_NIGHT },
        };
        /* indexed by (devotee<<3)|(repeater<<2)|(committed<<1)|nightowl */
        static const char *type_name[16] = {
            "The Free Spirit",       "The Night Scout",
            "The Adventurer",        "The Midnight Wanderer",
            "The Channel Hopper",    "The Midnight Zapper",
            "The Comfort Curator",   "The Night Ritualist",
            "The Catalog Sifter",    "The Night Miner",
            "The Completionist",     "The Deep Diver",
            "The Picky Superfan",    "The Restless Fan",
            "The True Believer",     "The Midnight Devotee",
        };

        int tt = 0, pos[4];
        char code[8];
        for (int i = 0; i < 4; i++) {
            bool hi = val[i] >= axis[i].mid;
            if (hi) tt |= 8 >> i;
            code[i*2]   = hi ? axis[i].hc : axis[i].lc;
            code[i*2+1] = (i < 3) ? ' ' : '\0';
            /* piecewise map so each axis' tipping point sits mid-track */
            pos[i] = (val[i] <= axis[i].mid)
                   ? val[i] * 50 / axis[i].mid
                   : 50 + (val[i] - axis[i].mid) * 50 / (100 - axis[i].mid);
        }

        const int TX0 = 104, TX1 = 216, ROWY = 62, ROWH = 30;
        int F = 14;
        for (int fr = export_mode ? F : 0; fr <= F; fr = anim_next(fr, F, 3)) {
            repaint_band(th, ROWY - 10, 4 * ROWH);
            for (int i = 0; i < 4; i++) {
                int yr = ROWY + i * ROWH;
                bool hi = val[i] >= axis[i].mid;
                unsigned bg = grad_at(th, yr);
                draw_capsule(th, TX0, yr, TX1, yr, 3,
                             blend565(bg, LCD_RGBPACK(255,255,255), 55));
                draw_capsule(th, (TX0+TX1)/2, yr - 5, (TX0+TX1)/2, yr + 5, 1,
                             blend565(bg, LCD_RGBPACK(255,255,255), 95));
                int cur = 50 + (int)ease_val(pos[i] - 50, fr, F);
                int mx = TX0 + (TX1 - TX0) * cur / 100;
                draw_disc(th, mx, yr, 5, th->num1, 256);
                rb->lcd_setfont(body_font);
                rb->lcd_set_drawmode(DRMODE_FG);
                int lw, lh;
                rb->lcd_set_foreground(hi ? COL_TEXT_DIM : COL_TEXT_LIGHT);
                rb->lcd_putsxy(14, yr - 6, axis[i].lo);
                rb->lcd_set_foreground(hi ? COL_TEXT_LIGHT : COL_TEXT_DIM);
                rb->lcd_getstringsize(axis[i].hi, &lw, &lh);
                rb->lcd_putsxy(SCREEN_W - 14 - lw, yr - 6, axis[i].hi);
            }
            if (fr == 0 || (export_mode && fr == F)) {
                /* markers start centred; in export the one drawn frame is
                 * already final and just needs the full-card push */
                page_dots(idx, th);
                present_card(dir);
                if (!export_mode)
                    continue;
            }
            rb->lcd_update_rect(0, ROWY - 10, SCREEN_W, 4 * ROWH);
            int btn = rb->button_get_w_tmo(HZ / 50);
            if (nav_button(btn)) { ret = btn; break; }
        }

        /* the reveal (a rigged log gets typed with perfect accuracy) */
        kicker(184, code, th->accent);
        if (cheat_rigged())
            center_text(202, "The Fraud", COL_CHEAT);
        else
            center_text(202, type_name[tt], COL_TEXT_LIGHT);
        rb->lcd_update_rect(0, 180, SCREEN_W, 44);
        return ret;
    }
#ifdef WRAPPED_WITH_ACH
    case CARD_ACH:
        return ach_wrapped_card(idx, dir);
#endif
    case CARD_OUTRO: {
        fill_gradient(th);
        draw_disc(th, 285, 40, 50, LCD_RGBPACK(255,255,255), 24);
        draw_disc(th, 35, 205, 56, LCD_RGBPACK(255,255,255), 20);
        kicker(40, "THAT'S A WRAP", th->accent);
        accent_underline(th, 60);
        if (!export_mode)
            center_text(64, "settings  >", COL_TEXT_DIM);
        long mins = total_seconds / 60;
        struct agg *a[1];
        int y = 88;
        rb->snprintf(buf2, sizeof buf2, "%ld minutes listened", mins);
        center_text(y, buf2, COL_TEXT_LIGHT); y += 24;
        rb->snprintf(buf2, sizeof buf2, "%ld plays  -  %d songs", total_plays, unique_tracks);
        center_text(y, buf2, COL_TEXT_LIGHT); y += 24;
        if (top_n(&t_artist, a, 1, TOP_PLAYS) == 1) {
            char fb[64];
            rb->snprintf(buf2, sizeof buf2, "#1 artist: %s", agg_name(a[0]));
            fit_text(buf2, SCREEN_W - 24, fb, sizeof fb);
            center_text(y, fb, th->accent);
        }

        /* milestone tracker: progress toward the next minutes badge */
        static const long stones[] =
            { 1000, 2500, 5000, 10000, 25000, 50000, 100000 };
        long next = 0;
        for (unsigned i = 0; i < sizeof(stones)/sizeof(stones[0]); i++)
            if (mins < stones[i]) { next = stones[i]; break; }
        if (next) {
            char nb[16];
            commafmt(next, nb, sizeof nb);
            rb->snprintf(buf2, sizeof buf2, "next badge: %s minutes", nb);
            center_text(162, buf2, COL_TEXT_DIM);
            int bx0 = 70, bx1 = SCREEN_W - 70, bary = 186;
            draw_capsule(th, bx0, bary, bx1, bary, 3,
                         blend565(grad_at(th, bary), LCD_RGBPACK(255,255,255), 55));
            int fill = (int)((long)(bx1 - bx0) * mins / next);
            if (fill > 3)
                draw_capsule(th, bx0, bary, bx0 + fill, bary, 3, th->accent);
        } else {
            center_text(174, "100,000+ minutes. you broke the scale.", COL_GOLD);
        }
        if (cheat_rigged())
            center_text(206, "play it straight next year", COL_CHEAT);
        else
            center_text(206, "see you next time", COL_TEXT_DIM);
        break;
    }
    default:
        fill_gradient(th);
        break;
    }

    page_dots(idx, th);
    present_card(dir);
    return ret;
}

/* boosted shell: a full card is gradient fills and blends edge to edge,
 * which the PP targets cannot animate at their idle clock */
static int draw_card(int idx, int dir)
{
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(true);
#endif
    int ret = draw_card_body(idx, dir);
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(false);
#endif
    return ret;
}

/* interactive week browser on the year card: wheel moves the cursor over
 * the week bar, SELECT opens that week's recap (wheel there flips to
 * adjacent weeks), MENU backs out. Returns SYS_USB_CONNECTED or 0. */
static int week_browse(void)
{
#ifdef SPUN_LOOKS
    if (spun_cfg.look != LOOK_CLASSIC && look_fonts_ok((1u << LF_N) - 1))
        return look_week_browse();
#endif
    const struct theme *th = &themes[CARD_YEAR];
    int cursor = year_cur_week();
    if (cursor < 0) cursor = 0;
    int pending = 0;

    for (;;) {
        /* bar with cursor + live footer for the hovered week */
        draw_week_bar(th, cursor);
        repaint_band(th, 178, 46);
        char rng[40], buf2[64];
        week_range(cursor, rng, sizeof rng);
        rb->snprintf(buf2, sizeof buf2, "week %d: %s", cursor + 1, rng);
        center_text(184, buf2, COL_TEXT_LIGHT);
        long m = week_secs[cursor] / 60;
        int wt = week_tier(week_secs[cursor]);
        if (wt) {
            static const char * const nm[] = { NULL, "SUPERWEEK",
                "ULTRAWEEK ?!", "HYPERWEEK ?!?", "GIGAWEEK ?!?!",
                "OMEGAWEEK ?!?!?" };
            rb->snprintf(buf2, sizeof buf2, "%ld min - %s", m, nm[wt]);
            center_text(202, buf2, tier_col[wt]);
        } else {
            rb->snprintf(buf2, sizeof buf2, "%ld min", m);
            center_text(202, buf2, COL_TEXT_DIM);
        }
        rb->lcd_update_rect(0, WB_Y - 6, SCREEN_W, WB_H + 12);
        rb->lcd_update_rect(0, 178, SCREEN_W, 46);

        int btn = pending ? pending : rb->button_get(true);
        pending = 0;
        if (btn == SYS_USB_CONNECTED)
            return btn;
        int base = btn & ~BUTTON_REPEAT;
        if (base == BUTTON_SCROLL_FWD || base == BUTTON_RIGHT) {
            if (cursor < n_weeks - 1) cursor++;
        } else if (base == BUTTON_SCROLL_BACK || base == BUTTON_LEFT) {
            if (cursor > 0) cursor--;
        } else if (base == BUTTON_SELECT) {
            int dir = 0;
            for (;;) {
                int b;
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
                rb->cpu_boost(true);   /* week_scan re-reads the log */
#endif
                b = draw_week_card(cursor, dir);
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
            /* repaint the year card under the browser, keep browsing */
            pending = draw_card(CARD_YEAR, 0);
        } else if (base == BUTTON_PLAY) {
            save_card();
            pending = draw_card(CARD_YEAR, 0);
        } else if (base == BUTTON_MENU) {
            return 0;
        }
    }
}

/* nicer body font for the cards (once; sysfixed stays on failure) */
static void wrapped_font_init(void)
{
    static bool font_tried = false;
    if (!font_tried) {
        int loaded = rb->font_load("/.rockbox/fonts/15-Adobe-Helvetica.fnt");
        if (loaded >= 0)
            body_font = loaded;
        font_tried = true;
    }
}

/* capacities picked by wrapped_load_data, reused by wrapped_reload */
static int g_cap;               /* list entries (songs + artists + albums) */

static bool wrapped_reload(void);

/* Load and aggregate the log into the tables/counters above. ask_year:
 * offer the year picker when the log spans several (Wrapped); pass false
 * for an unfiltered all-time crunch (achievements). Returns false when
 * there's nothing to show - the reason has already been splashed. */
/* the achievement watcher re-reads the log in the background, after
   every plugin the user runs: it must not speak (a new user's empty log
   splashed after each game) */
static bool wrapped_quiet;

/* Loading messages replace each other instead of stacking: a splash only
 * paints its own box, so a shorter one over a longer one (or over the year
 * picker) leaves the old edges showing. Every caller returns to a screen
 * that redraws in full, so clearing first is free. */
static void load_msg(const char *msg)
{
    if (wrapped_quiet)
        return;     /* the watcher reads on its own thread, behind the
                     * menu: nothing of it may touch the screen */
    rb->lcd_clear_display();
    rb->lcd_update();
    rb->splashf(0, "%s", msg);
}

static bool wrapped_load_data(bool ask_year)
{
    spun_cfg_load();

    /* grab the plugin buffer for aggregation */
    abuf = rb->plugin_get_buffer(&abuf_sz);
    abuf_used = 0;

#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(true);   /* dbmap + year pre-scan read the whole family */
#endif

    /* the database map claims the bottom of the buffer and survives
     * every reload; the aggregate tables live above the floor */
    dbmap_init();
    abuf_floor = abuf_used;

    /* the list takes what the player has left: all but the days table and
     * what the spotlight pages borrow later for two covers and decoding.
     * Per entry: itself, its index slots, and Year vs year's two counters. */
    {
        size_t avail = abuf_sz - abuf_floor;
        day_cap = avail > 1024 * 1024 ? 3660 : avail > 300 * 1024 ? 1830 : 750;
        size_t fixed = (size_t)day_cap * sizeof(struct daycount)
                     + 2 * BIG_PX * BIG_PX * sizeof(fb_data) + BIG_BUF + 8 * 1024;
        size_t room = avail > fixed ? avail - fixed : 0;
        long cap = (long)(room / (sizeof(struct agg) + 7));
        if (cap > 65534) {              /* past 16-bit slots: 4-byte ones */
            cap = (long)(room / (sizeof(struct agg) + 9));
            if (cap < 65535)
                cap = 65534;
        }
        while (cap > 200 && AG_BYTES(cap) + AG_YVY_BYTES(cap) > room)
            cap -= cap / 64 + 1;
        if (cap < 200)
            cap = 200;
        g_cap = (int)cap;
    }

    load_msg("Loading...");

    /* pick the data source once, up front: a scrobbler log that actually
     * holds data wins; otherwise the core's playback.log */
    {
        int have_scrob = log_probe(LOG_PATH);
        int have_pbl   = log_probe_playback();
        src_scrob = (have_scrob == 1) || (have_scrob >= 0 && have_pbl < 0);
    }

    /* If the log spans more than one year, the deck can show just one (so
     * 2026 stays viewable in 2027): asked each time, or the settings page's
     * standing answer. One year -> all-time, no prompt. "All time" skips
     * the pre-scan, which reads the whole log too (splash is already up). */
    filter_year = 0;
    if (ask_year && spun_cfg.deck_open != OPEN_ALLTIME) {
        int years[16];
        int ny = collect_years(years, 16);
        log_latest_year = ny > 0 ? years[0] : 0;
        if (ny > 1 && spun_cfg.deck_open == OPEN_NEWEST) {
            filter_year = years[0];
        } else if (ny > 1) {
            static char ylabel[17][12];
            struct opt_items opts[17];
            rb->strlcpy(ylabel[0], "All-time", sizeof(ylabel[0]));
            opts[0].string = (unsigned const char *)ylabel[0];
            opts[0].voice_id = -1;
            for (int i = 0; i < ny; i++) {
                rb->snprintf(ylabel[i + 1], sizeof(ylabel[i + 1]), "%d", years[i]);
                opts[i + 1].string = (unsigned const char *)ylabel[i + 1];
                opts[i + 1].voice_id = -1;
            }
            int choice = 1;                 /* default to the newest year */
            rb->set_option("Your year in music", &choice, RB_INT, opts, ny + 1, NULL);
            filter_year = (choice <= 0) ? 0 : years[choice - 1];
            load_msg("Loading...");     /* the crunch is still to come */
        }
    }

    /* the year-progress card describes the filtered year, else the RTC's
     * current year; with neither (all-time + unset clock) it stays empty */
    {
        struct tm *now = rb->get_time();
        display_year = !ask_year ? 0        /* achievements: no year card */
                     : filter_year ? filter_year
                     : (now && now->tm_year + 1900 >= 2005) ? now->tm_year + 1900
                     : 0;
        if (display_year) {
            /* weeks are real Mon-Sun calendar weeks: start the bar on the
             * Monday on or before Jan 1 (unix day 4 = Mon 1970-01-05) */
            long jan1 = days_from_civil(display_year, 1, 1);
            display_day0 = jan1 - (((jan1 - 4) % 7) + 7) % 7;
            n_weeks = (int)((days_from_civil(display_year + 1, 1, 1)
                             - display_day0 + 6) / 7);
        } else {
            display_day0 = 0x7fffffffL;   /* matches no timestamp */
            n_weeks = 52;
        }
    }

#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(false);          /* wrapped_reload holds its own boost */
#endif
    return wrapped_reload();
}

/* (Re-)crunch the log with the CURRENT filter_year: reset every aggregate,
 * rebuild the tables from the bump buffer and parse. Split out so the
 * achievements browser can swap to an all-time crunch and back without
 * re-running the year picker. */
static bool wrapped_reload_once(void)
{
    abuf_used = abuf_floor;      /* keep the dbmap, rebuild everything above */

    rb->memset(hour_hist, 0, sizeof(hour_hist));
    rb->memset(week_secs, 0, sizeof(week_secs));
    total_plays = total_skips = total_seconds = 0;
    ts_min = ts_max = 0;
    day_n = 0;

    if (!ag_init(g_cap)) {
        rb->splash(HZ*2, "Spun: out of memory");
        return false;
    }
    days = aalloc((size_t)day_cap * sizeof(struct daycount));
    if (!days) { rb->splash(HZ*2, "Spun: out of memory"); return false; }


    long n;
    if (src_scrob) {
        n = wrapped_parse();                  /* rich ID3-tagged scrobbles */
        cheat_judge_scrob();
    } else {
        /* get the core's buffered lines (and their sig update) on disk so
         * the bytes we hash and the sig we compare against line up */
        rb->add_playbacklog(NULL);
        struct pbl_sig sig_pre;
        bool sig_pre_ok = sig_read(&sig_pre);
        lrd_hash = PBL_HASH_BASIS;
        lrd_hash_n = 0;
        lrd_hash_on = true;
        n = playback_parse();                 /* the core's playback.log   */
        lrd_hash_on = false;
        cheat_judge(&sig_pre, sig_pre_ok);
    }

    if (n < 0 && !rb->global_settings->playback_log) {
        if (!wrapped_quiet)
            rb->splash(HZ*3, "Logging is off. Settings > Playback > Logging = On");
        log_empty = true;
        return false;
    }
    if (n < 0)
        n = 0;                  /* logging on, file not written yet */
    if (n == 0) {
        if (!wrapped_quiet)
            rb->splash(HZ*3, "Log is empty. Go listen to something!");
        log_empty = true;
        return false;
    }

    unique_tracks = 0;
    AG_EACH(a, K_TRACK)
        if (a->count > 0) unique_tracks++;

    /* rediscovery window: "not heard in a while", scaled to the log's span
     * (a third of it, clamped to 2..6 weeks) so the card works for a
     * month-old log as well as a full year */
    {
        unsigned long span = (ts_min && ts_max > ts_min)
                                 ? (unsigned long)(ts_max - ts_min) : 0;
        unsigned long gap = span / 3;
        if (gap < 14UL * 86400) gap = 14UL * 86400;
        if (gap > 45UL * 86400) gap = 45UL * 86400;
        redis_cutoff = ((unsigned long)ts_max > gap) ? ts_max - gap : 0;
    }
    return true;
}

static bool wrapped_reload(void)
{
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(true);           /* the crunch is the hot path on PP */
#endif
    bool ok = wrapped_reload_once();
    /* the verdict went guilty->innocent on a settled retry, so the parse
     * raced the disk and the aggregates came from those same racy reads:
     * crunch once more now that the family reads whole */
    if (cheat_healed)
        ok = wrapped_reload_once();
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    rb->cpu_boost(false);
#endif
    return ok;
}

/* ============================================================
 *  Settings: one step past the outro.
 *  SETTINGS:  Show stats for | Save all pages | Pages > | Achievements >
 *             | Danger zone > (red)
 *  Each page is one list; a dim footer explains the highlighted row.
 * ============================================================ */

/* each hideable page by its own title */
static const char *card_title(int idx)
{
    switch (idx) {
    case CARD_MINUTES: return "Minutes listened";
    case CARD_PLAYS:   return "Tracks played";
    case CARD_TOPARTIST: return "Your top artist";
    case CARD_ARTISTS: return "Top artists";
    case CARD_TOPSONG: return "Your top song";
    case CARD_SONGS:   return "Top songs";
    case CARD_ALBUMS:  return "Top albums";
    case CARD_CLOCK:   return "Listening clock";
    case CARD_NIGHT:   return "The 3am Club";
    case CARD_SKIPS:   return "Skip report";
    case CARD_LOYAL:   return "Never skipped";
    case CARD_REDIS:   return "Remember these?";
    case CARD_COMPARE: return "Year vs year";
    case CARD_HEAT:    return "Every day of it";
    case CARD_TYPE:    return "Listening type";
    default:           return "?";
    }
}

static const struct theme set_theme = {
    LCD_RGBPACK( 36, 42, 58), LCD_RGBPACK( 12, 14, 22),
    LCD_RGBPACK(240,244,255), LCD_RGBPACK(190,205,235), LCD_RGBPACK(150,205,255)
};
#ifdef WRAPPED_WITH_ACH
/* the rows that bench or delete history: red, and a step away */
static const struct theme danger_theme = {
    LCD_RGBPACK( 66, 24, 28), LCD_RGBPACK( 22,  8, 10),
    LCD_RGBPACK(255,240,238), LCD_RGBPACK(255,190,180), LCD_RGBPACK(255,120,105)
};
#endif
#define COL_DANGER  LCD_RGBPACK(255,120,105)

#define SET_TOP    42
#define SET_ROW_H  20
#define SET_MAX    (N_CARDS + 2)

struct set_item {
    const char *label;
    const char *value;          /* NULL: an action row */
    const char *help;           /* footer while highlighted; NULL = none */
    bool dim;                   /* value in the dim colour */
    bool gap;                   /* starts a group: a little air above */
    bool danger;                /* drawn red */
};

/* the highlighted row's help, word-wrapped onto up to 3 centred lines
 * at the bottom, under a faint rule */
static void set_help(const struct theme *th, const char *s)
{
    char ln[3][64];
    int nl = 0, w, h;
    rb->lcd_setfont(body_font);
    while (*s == ' ') s++;
    while (*s && nl < 3) {
        int fit = 0, e = 0;
        for (;;) {                       /* grow word by word */
            while (s[e] == ' ') e++;
            while (s[e] && s[e] != ' ') e++;
            if (e >= (int)sizeof ln[0])
                break;
            rb->memcpy(ln[nl], s, e);
            ln[nl][e] = '\0';
            rb->lcd_getstringsize(ln[nl], &w, &h);
            if (w > SCREEN_W - 24 && fit)
                break;
            fit = e;
            if (!s[e])
                break;
        }
        if (!fit)
            break;
        if (nl == 2 && s[fit])           /* out of lines: end with ".." */
            fit_text(s, SCREEN_W - 24, ln[nl], sizeof ln[0]);
        else {
            rb->memcpy(ln[nl], s, fit);
            ln[nl][fit] = '\0';
        }
        nl++;
        s += fit;
        while (*s == ' ') s++;
    }
    int lh = 17, y = SCREEN_H - 6 - nl * lh;
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_set_foreground(blend565(grad_at(th, y - 5),
                                    LCD_RGBPACK(255,255,255), 30));
    rb->lcd_hline(18, SCREEN_W - 19, y - 5);
    for (int i = 0; i < nl; i++)
        center_text(y + i * lh, ln[i], th->num1);
}

/* title + list with sel highlighted; *top scrolls to keep sel in view */
#ifdef SPUN_LOOKS
/* ---- Settings, Pages, Achievements and Danger zone in Bold / Poster ----
 * (inserted by v2_batch5_looks.py beside the Classic set_draw) */

/* the highlighted row's help: up to 3 wrapped lines at the bottom */
static void look_set_help(const struct look_pal *p, bool bold, const char *s)
{
    char ln[3][64];
    int nl = 0, f = look_font[LF_S15];
    while (*s == ' ') s++;
    while (*s && nl < 3) {
        int fit = 0, e = 0;
        for (;;) {                       /* grow word by word */
            while (s[e] == ' ') e++;
            while (s[e] && s[e] != ' ') e++;
            if (e >= (int)sizeof ln[0])
                break;
            rb->memcpy(ln[nl], s, e);
            ln[nl][e] = '\0';
            if (look_width(f, ln[nl]) > LCD_WIDTH - 32 && fit)
                break;
            fit = e;
            if (!s[e])
                break;
        }
        if (!fit)
            break;
        if (nl == 2 && s[fit])           /* out of lines: end with ".." */
            look_fit(f, s, LCD_WIDTH - 32, ln[nl], sizeof ln[0]);
        else {
            rb->memcpy(ln[nl], s, fit);
            ln[nl][fit] = '\0';
        }
        nl++;
        s += fit;
        while (*s == ' ') s++;
    }
    if (!nl)
        return;
    const int lh = 18, last = LCD_HEIGHT - 8;
    int first = last - (nl - 1) * lh;
    look_rect(16, first - 17, LCD_WIDTH - 32, 1,
              bold ? LOOK_WHITE : p->pink, bold ? 40 : 60, 0, 0);
    for (int i = 0; i < nl; i++)
        look_text(f, 16, first + i * lh, ln[i],
                  bold ? p->soft : blend565(p->bg, p->pink, 200));
}

/* one settings list in the active look; false = Classic */
static bool look_set_draw(const struct theme *th, const char *title,
                          const struct set_item *it, int n, int sel, int *top)
{
    if (spun_cfg.look == LOOK_CLASSIC || !look_fonts_ok((1u << LF_N) - 1))
        return false;
    struct look_pal p;
    look_pal_theme(th, &p);
    bool bold = spun_cfg.look == LOOK_BOLD;
    bool footer = false;
    for (int i = 0; i < n; i++)
        if (it[i].help) footer = true;
    int vis = footer ? 6 : 9;
    if (sel < *top) *top = sel;
    if (sel >= *top + vis) *top = sel - vis + 1;

    if (bold) {
        look_vgrad(p.g0[0], p.g0[1], p.g0[2], p.g1[0], p.g1[1], p.g1[2]);
        look_glow(276, 30, 110, p.glow[0], p.glow[1], p.glow[2], 36);
    } else {
        post_fill(&p);
        look_disc(312, -12, 58, p.shape, 256);
    }
    look_spaced(look_font[LF_B13], 16, 30, title, 2, bold ? p.accent : p.pink);

    unsigned red = bold ? COL_DANGER : look_dark(COL_DANGER, 175);
    int y = SET_TOP;
    for (int i = *top; i < n && i < *top + vis; i++) {
        if (it[i].gap && i != *top)
            y += 4;
        if (i == sel)
            look_rect(10, y, LCD_WIDTH - 20, SET_ROW_H, it[i].danger ? red
                      : (bold ? LOOK_WHITE : p.shape),
                      it[i].danger ? 80 : (bold ? 40 : 100), 3, 3);
        look_text(look_font[LF_S15], 18, y + 15, it[i].label,
                  it[i].danger ? red : (bold ? p.ink : p.pink));
        if (it[i].value) {
            unsigned vc = it[i].danger ? red
                        : it[i].dim ? (bold ? blend565(bold_at(&p, y), p.soft, 150)
                                            : blend565(p.bg, p.pink, 140))
                        : (bold ? p.accent : p.word);
            int w = look_width(look_font[LF_B13], it[i].value);
            look_text(look_font[LF_B13], LCD_WIDTH - 18 - w, y + 15, it[i].value, vc);
        }
        y += SET_ROW_H;
    }
    if (n > vis) {              /* slim scrollbar on the right edge */
        int y0 = SET_TOP + 3, y1 = SET_TOP + vis * SET_ROW_H - 5;
        int t0 = y0 + (y1 - y0) * *top / n;
        int t1 = y0 + (y1 - y0) * (*top + vis) / n;
        look_rect(LCD_WIDTH - 7, y0, 2, y1 - y0, bold ? LOOK_WHITE : p.pink,
                  bold ? 40 : 50, 1, 1);
        look_rect(LCD_WIDTH - 7, t0, 2, t1 - t0, bold ? p.accent : p.word, 256, 1, 1);
    }
    if (footer && sel >= 0 && sel < n && it[sel].help)
        look_set_help(&p, bold, it[sel].help);
    return true;
}
#endif /* SPUN_LOOKS */

static void set_draw(const struct theme *th, const char *title,
                     const struct set_item *it, int n, int sel, int *top)
{
#ifdef SPUN_LOOKS
    if (look_set_draw(th, title, it, n, sel, top))
        return;
#endif
    bool footer = false;
    for (int i = 0; i < n; i++)
        if (it[i].help) footer = true;
    int vis = footer ? 6 : 9;   /* rows on screen at once (help: 3 lines) */
    if (sel < *top) *top = sel;
    if (sel >= *top + vis) *top = sel - vis + 1;

    fill_gradient(th);
    kicker(12, title, th->accent);
    accent_underline(th, 32);
    int y = SET_TOP;
    for (int i = *top; i < n && i < *top + vis; i++) {
        if (it[i].gap && i != *top)
            y += 4;
        if (i == sel) {
            int cy = y + SET_ROW_H / 2 - 1;
            unsigned hl = it[i].danger
                ? blend565(grad_at(th, cy), COL_DANGER, 70)
                : blend565(grad_at(th, cy), LCD_RGBPACK(255,255,255), 44);
            draw_capsule(th, 20, cy, SCREEN_W - 20, cy, 9, hl);
        }
        int w, h;
        rb->lcd_setfont(body_font);
        rb->lcd_set_drawmode(DRMODE_FG);
        if (it[i].value) {
            rb->lcd_getstringsize(it[i].value, &w, &h);
            rb->lcd_set_foreground(it[i].danger && i != sel ? COL_DANGER
                                   : it[i].dim ? COL_TEXT_DIM : th->accent);
            rb->lcd_putsxy(SCREEN_W - 18 - w, y + 2, it[i].value);
        }
        rb->lcd_set_foreground(it[i].danger && i != sel ? COL_DANGER
                                                         : COL_TEXT_LIGHT);
        rb->lcd_putsxy(18, y + 2, it[i].label);
        y += SET_ROW_H;
    }
    if (n > vis) {              /* slim scrollbar on the right edge */
        int y0 = SET_TOP + 3, y1 = SET_TOP + vis * SET_ROW_H - 5;
        int t0 = y0 + (y1 - y0) * *top / n;
        int t1 = y0 + (y1 - y0) * (*top + vis) / n;
        draw_capsule(th, SCREEN_W - 6, y0, SCREEN_W - 6, y1, 1,
                     blend565(grad_at(th, (y0 + y1) / 2), LCD_RGBPACK(255,255,255), 40));
        draw_capsule(th, SCREEN_W - 6, t0, SCREEN_W - 6, t1, 1, th->accent);
    }
    if (footer && sel >= 0 && sel < n && it[sel].help)
        set_help(th, it[sel].help);
}

enum set_row {
    SR_OPEN, SR_LOOK, SR_TRANS, SR_SAVE, SR_FAVS, SR_PAGES,
#ifdef WRAPPED_WITH_ACH
    SR_ACH, SR_ORDER, SR_WATCH, SR_TEST,
    SR_DANGER, SR_WIPE, SR_RESET, SR_PURGE,
#endif
    SR_PAGE0                    /* + card id: that page's show/hide */
};

static int set_act(int row);

typedef int (*set_fill_fn)(struct set_item *it, int *row);

/* one settings list. fill() rebuilds the rows on every redraw (values
 * change as they're toggled); SELECT runs set_act() on the row. Returns
 * 0 = back, 1 = the deck must close, SYS_USB_CONNECTED. top_exits: one
 * deliberate click above the first row also goes back (the main page,
 * onto the outro; a fast spin stops at the top). */
static int set_menu(const struct theme *th, const char *title,
                    set_fill_fn fill, bool top_exits, bool slide_in)
{
    struct set_item it[SET_MAX];
    int row[SET_MAX];
    int sel = 0, top = 0, n = 0;
    bool dirty = true;
    for (;;) {
        if (dirty) {
            n = fill(it, row);
            if (sel >= n)
                sel = n - 1;
            set_draw(th, title, it, n, sel, &top);
            if (slide_in) { present_card(+1); slide_in = false; }
            else rb->lcd_update();
            dirty = false;
        }
        int btn = rb->button_get(true);
        if (btn == SYS_USB_CONNECTED)
            return SYS_USB_CONNECTED;
        int base = btn & ~BUTTON_REPEAT;
        if (base == BUTTON_SCROLL_FWD) {
            if (sel < n - 1) { sel++; dirty = true; }
        } else if (base == BUTTON_SCROLL_BACK) {
            if (sel > 0) { sel--; dirty = true; }
            else if (top_exits && !(btn & BUTTON_REPEAT))
                return 0;
        } else if (btn == BUTTON_MENU || btn == BUTTON_LEFT) {
            return 0;
        } else if (btn == BUTTON_SELECT) {
            int r = set_act(row[sel]);
            if (r)
                return r;
            dirty = true;
        }
    }
}

#define SET_ADD(r, l, v, h) do { row[n] = (r); it[n].label = (l); \
        it[n].value = (v); it[n].help = (h); \
        it[n].dim = it[n].gap = it[n].danger = false; n++; } while (0)

static int fill_main(struct set_item *it, int *row)
{
    static const char * const open_v[OPEN_N] = {
        "Ask", "Latest year", "All time" };
    static char latest_h[48];
    int ly = log_latest_year;
    if (!ly && !filter_year && ts_max) {   /* all-time crunch: its end */
        int m, d;
        civil_from_days(ts_max / 86400, &ly, &m, &d);
    }
    if (ly)
        rb->snprintf(latest_h, sizeof latest_h,
                     "Opens the latest year in the log (%d)", ly);
    else
        rb->strlcpy(latest_h, "Opens the latest year in the log",
                    sizeof latest_h);
    const char *open_h[OPEN_N] = {
        "Choose a year every time you open",
        latest_h,
        "Opens your all-time log" };
    int n = 0;
    SET_ADD(SR_OPEN, "Show stats for", open_v[spun_cfg.deck_open],
            open_h[spun_cfg.deck_open]);
#ifdef SPUN_LOOKS
    static const char * const look_v[LOOK_N] = { "Classic", "Bold", "Poster" };
    static const char * const look_h[LOOK_N] = {
        "The original Spun pages",
        "Big type and charts on dark colours",
        "Big type and shapes on light colours" };
    SET_ADD(SR_LOOK, "Look", look_v[spun_cfg.look], look_h[spun_cfg.look]);
    static const char * const trans_v[2] = { "Smooth", "Classic" };
    SET_ADD(SR_TRANS, "Transitions", trans_v[spun_cfg.transition ? 1 : 0],
            "How a page change looks");
    it[n - 1].dim = spun_cfg.look == LOOK_CLASSIC;   /* Classic pages wipe */
#endif
    if (!log_empty)
        SET_ADD(SR_SAVE, "Save all pages", NULL,
                "Saves screenshots of all pages in /wrapped_cards");
    if (!log_empty)
        SET_ADD(SR_FAVS, "Favourites playlist", NULL,
                "Saves your 100 most played songs as a playlist");
    SET_ADD(SR_PAGES, "Pages", ">", "Hide pages you dislike here");
#ifdef WRAPPED_WITH_ACH
    SET_ADD(SR_ACH, "Achievements", ">", "Achievements/achwatch settings");
    SET_ADD(SR_DANGER, "Danger zone", ">", "Reset achievements or all your history");
    it[n - 1].gap = it[n - 1].danger = true;
#endif
    return n;
}

static int fill_pages(struct set_item *it, int *row)
{
    int n = 0;
    for (int i = 0; i < N_CARDS; i++) {
        if (!card_hideable(i))
            continue;
        bool hid = card_user_hidden(i);
        SET_ADD(SR_PAGE0 + i, card_title(i), hid ? "Hidden" : "Shown", NULL);
        it[n - 1].dim = hid;
    }
    return n;
}

#ifdef WRAPPED_WITH_ACH
static bool set_watch_live;     /* the watcher was running when Spun opened */

static int fill_ach(struct set_item *it, int *row)
{
    int n = 0;
    bool bd = spun_cfg.badge_bydate;
    SET_ADD(SR_ORDER, "Achievements order", bd ? "Unlock date" : "Ladder",
            bd ? "Newest unlocks first" : "Grouped by type");
    bool off = rb->file_exists(ACHWATCH_OFF_FLAG);
    SET_ADD(SR_WATCH, "Achievement watcher",
            off ? "Off" : set_watch_live ? "On" : "On at restart",
            "Shows a popup when you unlock an achievement");
    it[n - 1].dim = off;
    if (!off && set_watch_live)
        SET_ADD(SR_TEST, "Send test toast", NULL,
                "Test popup functionality. (appears 5s after closing Spun)");
    return n;
}

static int fill_danger(struct set_item *it, int *row)
{
    int n = 0;
    SET_ADD(SR_WIPE, "Delete achievement progress", NULL,
            "Resets achievements (saves a backup)");
    SET_ADD(SR_RESET, "Start over completely", NULL,
            "Deletes achievement progress and log (saves backups)");
    SET_ADD(SR_PURGE, "Delete Spun backups", NULL,
            "Delete saved backups. Irreversible, not recommended. "
            "(will ask for confirmation)");
    return n;
}

static void watch_test_request(void)
{
    int fd = rb->open(ACHWATCH_TEST_REQ, O_WRONLY | O_CREAT, 0666);
    if (fd < 0)
        return;
    off_t at = rb->lseek(fd, 0, SEEK_END);
    if (at >= 0 && at < ACHWATCH_TEST_MAX * 4) {
        int32_t now = (int32_t)*rb->current_tick;
        rb->write(fd, &now, 4);
    }
    rb->close(fd);
    rb->splash(HZ, "Toast 5 s after you leave Spun");
}

static void purge_backups_ask(void)
{
    static const char *lines[] = {
        "Delete the .bak backups?",
        "This one is for real.",
        "There is no way back.",
    };
    const struct text_message msg = { lines, 3 };
    if (!spun_yes(&msg))
        return;
    int n = spun_purge_backups();
    if (n > 0)
        rb->splashf(HZ * 2, "%d backup file%s deleted", n, n == 1 ? "" : "s");
    else
        rb->splash(HZ * 2, "No backups to delete");
}
#endif
#undef SET_ADD

/* returns 0 = stay, 1 = the deck must close, SYS_USB_CONNECTED */
static int set_act(int row)
{
    int r = 0;
    switch (row) {
    case SR_OPEN:
        spun_cfg.deck_open = (spun_cfg.deck_open + 1) % OPEN_N;
        spun_cfg_save();
        break;
    case SR_LOOK:
#ifdef SPUN_LOOKS
        spun_cfg.look = (spun_cfg.look + 1) % LOOK_N;
        spun_cfg_save();
#endif
        break;
    case SR_TRANS:
#ifdef SPUN_LOOKS
        spun_cfg.transition = spun_cfg.transition ? 0 : 1;
        spun_cfg_save();
#endif
        break;
    case SR_SAVE:
        export_deck();
        break;
    case SR_FAVS:
        fav_playlist();
        break;
    case SR_PAGES:
        r = set_menu(&set_theme, "PAGES", fill_pages, false, false);
        break;
#ifdef WRAPPED_WITH_ACH
    case SR_ACH:
        r = set_menu(&set_theme, "ACHIEVEMENTS", fill_ach, false, false);
        break;
    case SR_ORDER:
        spun_cfg.badge_bydate ^= 1;
        spun_cfg_save();
        break;
    case SR_WATCH:
        if (rb->file_exists(ACHWATCH_OFF_FLAG)) {
            rb->remove(ACHWATCH_OFF_FLAG);
        } else {
            int fd = rb->open(ACHWATCH_OFF_FLAG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd >= 0) { rb->write(fd, "1", 1); rb->close(fd); }
            rb->remove(ACHWATCH_TEST_REQ);
        }
        break;
    case SR_TEST:
        watch_test_request();
        break;
    case SR_DANGER:
        r = set_menu(&danger_theme, "DANGER ZONE", fill_danger, false, false);
        break;
    case SR_WIPE:
        ach_set_wipe();
        break;
    case SR_RESET:
        if (ach_set_start_over())
            r = 1;
        break;
    case SR_PURGE:
        purge_backups_ask();
        break;
#endif
    default:
        if (row >= SR_PAGE0 && row < SR_PAGE0 + N_CARDS) {
            hide_mask ^= (uint32_t)1 << (row - SR_PAGE0);
            hide_save();
        }
        break;
    }
    if (r)
        return r;
    rb->button_clear_queue();
    return 0;
}

/* returns 0 = back onto the outro, 1 = close the deck, SYS_USB_CONNECTED */
static int settings_page(void)
{
    return set_menu(&set_theme, "SETTINGS", fill_main, true, true);
}

/* returns PLUGIN_OK normally, PLUGIN_USB_CONNECTED if unplugged mid-view */
static int wrapped_show(void)
{
    wrapped_font_init();
    log_empty = false;
    bool have = wrapped_load_data(true);
    if (!have && !log_empty)
        return PLUGIN_OK;               /* out of memory: nothing to show */
    hide_load();
#ifdef WRAPPED_WITH_ACH
    set_watch_live = !rb->file_exists(ACHWATCH_OFF_FLAG);
#endif
    if (!have) {
        /* nothing logged yet (a new install, or right after Start over):
         * Settings still opens, so the watcher and the backups stay in
         * reach. MENU there leaves Spun. */
        int r = settings_page();
        rb->lcd_setfont(FONT_SYSFIXED);
        return r == SYS_USB_CONNECTED ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
    }

    /* card loop */
    int card = 0;
    rb->button_clear_queue();
    int btn = draw_card(card, 0);
    for (;;) {
        if (btn == 0)
            btn = rb->button_get(true);

        if (btn == SYS_USB_CONNECTED) {
            rb->lcd_setfont(FONT_SYSFIXED);
            return PLUGIN_USB_CONNECTED;
        }
        /* continuous wheel rotation posts repeat-flagged events */
        int base = btn & ~BUTTON_REPEAT;

        /* a held SELECT does nothing: pages are hidden in Settings > Pages
         * (the old hold-to-hide fired from a thumb resting on the button).
         * Caught first so the repeats can't reach the SELECT handlers. */
        if (base == BUTTON_SELECT && (btn & BUTTON_REPEAT)) {
            btn = 0;
            continue;
        }

        if (base == BUTTON_SCROLL_FWD || base == BUTTON_RIGHT) {
            int nx = card + 1;
            while (nx < N_CARDS && card_hidden(nx)) nx++;
            if (nx < N_CARDS) { card = nx; btn = draw_card(card, +1); continue; }
            /* one deliberate step past the outro (a fast spin stops there) */
            if (!(btn & BUTTON_REPEAT)) {
                int r = settings_page();
                if (r == SYS_USB_CONNECTED) {
                    rb->lcd_setfont(FONT_SYSFIXED);
                    return PLUGIN_USB_CONNECTED;
                }
                if (r)                 /* "start over" ran: this deck     */
                    break;             /* describes data that's gone      */
                rb->button_clear_queue();
                btn = draw_card(card, -1);
                continue;
            }
#ifdef WRAPPED_WITH_ACH
        } else if (base == BUTTON_SELECT && card == CARD_ACH) {
            /* the achievements card is interactive: SELECT browses badges */
            if (ach_browse() == SYS_USB_CONNECTED) {
                rb->lcd_setfont(FONT_SYSFIXED);
                return PLUGIN_USB_CONNECTED;
            }
            if (ach_reset_ran)     /* "start over": this deck describes */
                break;             /* data that no longer exists        */
            btn = draw_card(card, 0);
            continue;
#endif
        } else if (base == BUTTON_SELECT && card == CARD_YEAR && display_year) {
            /* the year card is interactive: SELECT browses the week bar
             * (unless there's no year to browse - all-time with unset RTC -
             * where week math on the sentinel day0 would render garbage) */
            if (week_browse() == SYS_USB_CONNECTED) {
                rb->lcd_setfont(FONT_SYSFIXED);
                return PLUGIN_USB_CONNECTED;
            }
            btn = draw_card(card, 0);
            continue;
        } else if (base == BUTTON_SCROLL_BACK || base == BUTTON_LEFT) {
            int nx = card - 1;
            while (nx > 0 && card_hidden(nx)) nx--;
            if (nx >= 0) { card = nx; btn = draw_card(card, -1); continue; }
        } else if (base == BUTTON_PLAY) {
            save_card();
            btn = draw_card(card, 0);
            continue;
        } else if (base == BUTTON_MENU) {
            /* MENU alone exits now: a plain SELECT must stay quiet so
             * holding it (hide gesture) doesn't fall out of the deck */
            break;
        }
        btn = 0;
    }
    rb->lcd_setfont(FONT_SYSFIXED);
    return PLUGIN_OK;
}

#endif /* WRAPPED_CORE_H */
