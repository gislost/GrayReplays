/*
 * GrayReplays for TI-84 Plus CE
 * NQ / ES 1-minute bar replay backtester.
 * Data packs (GH<tag>, GN<tag><k>, GE<tag><k>) are made on the PC with grpack.py.
 */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <graphx.h>
#include <fileioc.h>
#include <ti/getcsc.h>
#include <keypadc.h>
#include <ti/screen.h>

/* ------------------------------------------------------------------ colors */
enum { C_BG = 0, C_GRID, C_TEXT, C_UP, C_DN, C_DIM, C_BLUE, C_YEL, C_WHITE, C_BAR, C_ORG, C_DAY, C_SEL, C_BLACK, C_BOXF, C_OTEF, C_FVGU, C_FVGD };

static void set_palette(void)
{
    gfx_palette[C_BG]    = gfx_RGBTo1555(19, 23, 34);
    gfx_palette[C_GRID]  = gfx_RGBTo1555(38, 42, 54);
    gfx_palette[C_TEXT]  = gfx_RGBTo1555(209, 212, 220);
    gfx_palette[C_UP]    = gfx_RGBTo1555(38, 166, 154);
    gfx_palette[C_DN]    = gfx_RGBTo1555(239, 83, 80);
    gfx_palette[C_DIM]   = gfx_RGBTo1555(120, 123, 134);
    gfx_palette[C_BLUE]  = gfx_RGBTo1555(66, 133, 255);
    gfx_palette[C_YEL]   = gfx_RGBTo1555(247, 201, 72);
    gfx_palette[C_WHITE] = gfx_RGBTo1555(255, 255, 255);
    gfx_palette[C_BAR]   = gfx_RGBTo1555(30, 34, 45);
    gfx_palette[C_ORG]   = gfx_RGBTo1555(255, 152, 0);
    gfx_palette[C_DAY]   = gfx_RGBTo1555(70, 74, 92);
    gfx_palette[C_SEL]   = gfx_RGBTo1555(50, 70, 120);
    gfx_palette[C_BLACK] = gfx_RGBTo1555(0, 0, 0);
    gfx_palette[C_BOXF]  = gfx_RGBTo1555(30, 44, 78);
    gfx_palette[C_OTEF]  = gfx_RGBTo1555(66, 56, 22);
    gfx_palette[C_FVGU]  = gfx_RGBTo1555(22, 62, 60);
    gfx_palette[C_FVGD]  = gfx_RGBTo1555(74, 32, 36);
}

/* ------------------------------------------------------------------ helpers */
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint24_t rd24(const uint8_t *p) { return (uint24_t)p[0] | ((uint24_t)p[1] << 8) | ((uint24_t)p[2] << 16); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd24(p) | ((uint32_t)p[3] << 24); }

static void text(const char *s, int x, int y, uint8_t col)
{
    gfx_SetTextFGColor(col);
    gfx_PrintStringXY(s, x, y);
}

static void text_c(const char *s, int y, uint8_t col)
{
    text(s, (320 - (int)gfx_GetStringWidth(s)) / 2, y, col);
}

/* ------------------------------------------------------------------ pack */
#define MAXPART 10
static const uint8_t *hdr;
static uint24_t N;
static uint8_t nparts;
static uint24_t perpart;
static int base[2];
static uint16_t nseg;
static const uint8_t *segs;
static const uint8_t *part[2][MAXPART];
static char tag[7];
static char label[25];
static const char *SYM[2] = { "NQ", "ES" };

#define SEG_IDX(s) rd24(segs + (uint24_t)(s) * 9)
#define SEG_MIN(s) rd32(segs + (uint24_t)(s) * 9 + 3)
#define SEG_OFF(s) ((int16_t)rd16(segs + (uint24_t)(s) * 9 + 7))

static uint16_t segc;

static uint16_t seg_of(uint24_t i)
{
    uint16_t lo, hi;
    if (segc < nseg && SEG_IDX(segc) <= i && (segc + 1 >= nseg || SEG_IDX(segc + 1) > i))
        return segc;
    if (segc + 1 < nseg && SEG_IDX(segc + 1) <= i && (segc + 2 >= nseg || SEG_IDX(segc + 2) > i))
        return ++segc;
    lo = 0; hi = nseg - 1;
    while (lo < hi) {
        uint16_t mid = (uint16_t)((lo + hi + 1) / 2);
        if (SEG_IDX(mid) <= i) lo = mid; else hi = mid - 1;
    }
    return segc = lo;
}

/* unix minutes of candle i */
static uint32_t umin(uint24_t i)
{
    uint16_t s = seg_of(i);
    return SEG_MIN(s) + (i - SEG_IDX(s));
}

/* New York local minutes since 1970 of candle i */
static uint32_t lmin(uint24_t i)
{
    uint16_t s = seg_of(i);
    return (uint32_t)((int32_t)(SEG_MIN(s) + (i - SEG_IDX(s))) + SEG_OFF(s));
}

typedef struct { int o, h, l, c; } candle_t;

static void rd_candle(uint8_t s, uint24_t i, candle_t *k)
{
    uint8_t p = (uint8_t)(i / perpart);
    uint16_t li = (uint16_t)(i - (uint24_t)p * perpart);
    const uint8_t *d = part[s][p];
    const uint8_t *r = d + 11 + (uint24_t)li * 5;
    int o = rd16(r);
    if (r[2] == 255 && r[3] == 255 && r[4] == 255) {
        uint24_t cnt = rd24(d + 6);
        uint16_t lo = 0, hi = rd16(d + 9);
        const uint8_t *ov = d + 11 + cnt * 5;
        while (lo < hi) {
            uint16_t mid = (uint16_t)((lo + hi) / 2);
            uint16_t v = rd16(ov + (uint24_t)mid * 10);
            if (v == li) {
                const uint8_t *e = ov + (uint24_t)mid * 10;
                k->o = rd16(e + 2) + base[s];
                k->h = rd16(e + 4) + base[s];
                k->l = rd16(e + 6) + base[s];
                k->c = rd16(e + 8) + base[s];
                return;
            }
            if (v < li) lo = mid + 1; else hi = mid;
        }
    }
    k->o = o + base[s];
    k->h = o + r[2] + base[s];
    k->l = o - r[3] + base[s];
    k->c = k->l + r[4];
}

static const uint8_t *open_ptr(const char *name)
{
    uint8_t h = ti_Open(name, "r");
    const uint8_t *p;
    if (!h) return NULL;
    p = ti_GetDataPtr(h);
    ti_Close(h);
    return p;
}

/* ------------------------------------------------------------------ red-folder news (optional GW<tag>) */
static const uint8_t *nw;
static uint16_t nnw;
#define NW_REC 24
#define NW_MIN(k) rd32(nw + 7 + (uint24_t)(k) * NW_REC)
#define NW_LAB(k) ((const char *)nw + 7 + (uint24_t)(k) * NW_REC + 4)

/* first news event at/after unix minute m (nnw if none) */
static uint16_t nw_at(uint32_t m)
{
    uint16_t lo = 0, hi = nnw;
    while (lo < hi) {
        uint16_t mid = (uint16_t)((lo + hi) / 2);
        if (NW_MIN(mid) < m) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static uint16_t newshit; /* 1 + index of the news event the last step landed on */

static char errmsg[40];

static bool load_pack(const char *hname)
{
    char nm[9];
    uint8_t s, k;
    hdr = open_ptr(hname);
    if (!hdr || memcmp(hdr, "GRPK", 4) || hdr[4] != 1) { strcpy(errmsg, "Bad header"); return false; }
    memcpy(tag, hdr + 5, 6); tag[6] = 0;
    N = rd24(hdr + 11);
    nparts = hdr[14];
    perpart = rd24(hdr + 15);
    base[0] = (int)rd24(hdr + 18);
    base[1] = (int)rd24(hdr + 21);
    nseg = rd16(hdr + 24);
    memcpy(label, hdr + 26, 24); label[24] = 0;
    segs = hdr + 50;
    segc = 0;
    if (nparts > MAXPART || N < 2) { strcpy(errmsg, "Bad header"); return false; }
    for (s = 0; s < 2; s++)
        for (k = 0; k < nparts; k++) {
            sprintf(nm, "G%c%s%u", s ? 'E' : 'N', tag, k);
            part[s][k] = open_ptr(nm);
            if (!part[s][k] || memcmp(part[s][k], "GRDT", 4)) {
                sprintf(errmsg, "Missing appvar %s", nm);
                return false;
            }
        }
    sprintf(nm, "GW%s", tag);
    nw = open_ptr(nm);
    nnw = (nw && !memcmp(nw, "GRNW", 4)) ? rd16(nw + 5) : 0;
    return true;
}

/* ------------------------------------------------------------------ date/time */
static const char *WDAY[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

/* "Tue 10/13 09:31" from local minutes */
static void fmt_time(char *out, uint32_t lm)
{
    int32_t days = (int32_t)(lm / 1440);
    int mins = (int)(lm % 1440);
    int32_t z = days + 719468;
    int32_t era = z / 146097;
    int32_t doe = z - era * 146097;
    int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int32_t mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1);
    int m = (int)(mp < 10 ? mp + 3 : mp - 9);
    sprintf(out, "%s %02d/%02d %02d:%02d", WDAY[(days + 4) % 7], m, d, mins / 60, mins % 60);
}

/* ------------------------------------------------------------------ number formatting */
static void fmt_price(char *out, int t)
{
    sprintf(out, "%d.%02d", t >> 2, (t & 3) * 25);
}

/* points from ticks, signed, ".00" dropped when whole */
static void fmt_pts(char *out, int t)
{
    int a = t < 0 ? -t : t;
    if (a & 3) sprintf(out, "%s%d.%02d", t < 0 ? "-" : "", a >> 2, (a & 3) * 25);
    else sprintf(out, "%s%d", t < 0 ? "-" : "", a >> 2);
}

static void fmt_money(char *out, int32_t cents)
{
    int32_t a = cents < 0 ? -cents : cents;
    sprintf(out, "%c$%ld.%02ld", cents < 0 ? '-' : '+', (long)(a / 100), (long)(a % 100));
}

static void fmt_r(char *out, int32_t r100)
{
    int32_t a = r100 < 0 ? -r100 : r100;
    sprintf(out, "%c%ld.%02ldR", r100 < 0 ? '-' : '+', (long)(a / 100), (long)(a % 100));
}

/* ------------------------------------------------------------------ state */
typedef struct {
    uint8_t on, sym, micro, qty;
    int8_t side;
    int entry, stop, tgt;
    uint24_t ei;
} pos_t;

typedef struct {
    uint8_t sym, micro, qty, why;
    int8_t side;
    int entry, exitp, stopd;
    uint24_t ei, xi;
} trade_t;

#define MAXTR 250
typedef struct {
    char magic[4];
    uint24_t cur;
    uint8_t tf, view, tsym, zoom, speed, micro;
    int stopT[2], tgtT[2];
    uint24_t risk;
    pos_t pos;
    uint16_t ntr;
} save_t;

static save_t st;
static trade_t tr[MAXTR];
#define pos st.pos

static const uint8_t TFMIN[4] = { 1, 5, 15, 60 };
static uint16_t tfm = 1; /* timeframe in minutes (1..1440) */
static void fmt_tf(char *o)
{
    if (tfm >= 1440 && tfm % 1440 == 0) sprintf(o, "%uD", tfm / 1440);
    else if (tfm >= 60 && tfm % 60 == 0) sprintf(o, "%uh", tfm / 60);
    else sprintf(o, "%um", tfm);
}
#define NZOOM 7
static const uint8_t CELL[NZOOM] = { 1, 2, 3, 5, 7, 9, 13 };
#define BW(c) ((c) > 2 ? (c) - 2 : 1)
/* price-axis scale (percent of auto range), index 4 = auto */
#define NVSC 9
static const uint16_t VSC[NVSC] = { 30, 45, 60, 80, 100, 130, 170, 230, 320 };
static uint8_t vsc = 4;
static const uint16_t SPDMS[5] = { 700, 300, 120, 40, 0 };
static const uint8_t SPDN[5] = { 1, 1, 1, 1, 4 };
static const int16_t TVC[2][2] = { { 500, 50 }, { 1250, 125 } }; /* cents per tick [sym][micro] */
static const char *CNAME[2][2] = { { "NQ", "MNQ" }, { "ES", "MES" } };

static bool playing;
static bool exited;
static char msg[44];
static clock_t msg_until;

static void say(const char *s)
{
    strncpy(msg, s, sizeof msg - 1);
    msg[sizeof msg - 1] = 0;
    msg_until = clock() + 3 * CLOCKS_PER_SEC;
}

static int32_t trade_cents(const trade_t *t)
{
    return (int32_t)(t->exitp - t->entry) * t->side * t->qty * TVC[t->sym][t->micro];
}

static int32_t trade_r100(const trade_t *t)
{
    return (int32_t)(t->exitp - t->entry) * t->side * 100 / t->stopd;
}

/* ------------------------------------------------------------------ trading */
static void close_pos(int price, uint8_t why)
{
    trade_t *t;
    char a[16], b[16], m[44];
    if (!pos.on) return;
    if (st.ntr >= MAXTR) { memmove(tr, tr + 1, sizeof(trade_t) * (MAXTR - 1)); st.ntr = MAXTR - 1; }
    t = &tr[st.ntr++];
    t->sym = pos.sym; t->micro = pos.micro; t->qty = pos.qty; t->why = why; t->side = pos.side;
    t->entry = pos.entry; t->exitp = price;
    t->stopd = pos.side > 0 ? pos.entry - pos.stop : pos.stop - pos.entry;
    t->ei = pos.ei; t->xi = st.cur;
    pos.on = 0;
    exited = true;
    fmt_money(a, trade_cents(t));
    fmt_r(b, trade_r100(t));
    sprintf(m, "%s %s %s", why == 'S' ? "STOPPED" : why == 'T' ? "TARGET" : "CLOSED", a, b);
    say(m);
}

static void check_exit(void)
{
    candle_t k;
    if (!pos.on) return;
    rd_candle(pos.sym, st.cur, &k);
    if (pos.side > 0) {
        if (k.l <= pos.stop) close_pos(k.o < pos.stop ? k.o : pos.stop, 'S');
        else if (k.h >= pos.tgt) close_pos(pos.tgt, 'T');
    } else {
        if (k.h >= pos.stop) close_pos(k.o > pos.stop ? k.o : pos.stop, 'S');
        else if (k.l <= pos.tgt) close_pos(pos.tgt, 'T');
    }
}

static int qty_for(uint8_t s)
{
    int32_t per = (int32_t)st.stopT[s] * TVC[s][st.micro];
    int32_t q = per > 0 ? (int32_t)st.risk * 100 / per : 0;
    return q > 99 ? 99 : (int)q;
}

static void open_pos(int8_t side)
{
    candle_t k;
    uint8_t s = st.tsym;
    int q;
    char m[44], a[16];
    if (pos.on) {
        if (pos.side == side) { say(side > 0 ? "Already long" : "Already short"); return; }
        rd_candle(pos.sym, st.cur, &k);
        close_pos(k.c, 'M');
        return;
    }
    q = qty_for(s);
    if (q < 1) {
        fmt_money(a, (int32_t)st.stopT[s] * TVC[s][st.micro]);
        sprintf(m, "Risk too small: 1 %s = %s", CNAME[s][st.micro], a + 1);
        say(m);
        return;
    }
    rd_candle(s, st.cur, &k);
    pos.on = 1; pos.sym = s; pos.micro = st.micro; pos.qty = (uint8_t)q; pos.side = side;
    pos.entry = k.c;
    pos.stop = k.c - side * st.stopT[s];
    pos.tgt = k.c + side * st.tgtT[s];
    pos.ei = st.cur;
    fmt_price(a, k.c);
    sprintf(m, "%s %d %s @ %s", side > 0 ? "BUY" : "SELL", q, CNAME[s][st.micro], a);
    say(m);
}

/* ------------------------------------------------------------------ stepping */
static bool step1(void)
{
    uint32_t a;
    uint16_t k;
    if (st.cur + 1 >= N) { playing = false; say("End of data pack"); return false; }
    a = umin(st.cur);
    st.cur++;
    if (nnw) {
        k = nw_at(a + 1);
        if (k < nnw && NW_MIN(k) <= umin(st.cur)) newshit = k + 1;
    }
    check_exit();
    return true;
}

static uint32_t bkt(uint24_t i) { return (lmin(i) + 360) / tfm; }

static void step_bar(void)
{
    uint16_t P = tfm;
    uint32_t b;
    if (!step1() || P == 1) return;
    b = bkt(st.cur);
    while (st.cur + 1 < N && bkt(st.cur + 1) == b) step1();
}

static void step_back(void)
{
    uint16_t P = tfm;
    uint32_t b;
    uint24_t i = st.cur;
    if (pos.on) { say("Close the trade to step back"); return; }
    if (P > 1) {
        b = bkt(i);
        while (i > 0 && bkt(i - 1) == b) i--;
    }
    if (i == 0) { say("Start of data pack"); return; }
    st.cur = i - 1;
}

/* index of the first candle at/after local time-of-day T (minutes) that is after `from`; 0 if none */
static uint24_t find_time(uint24_t from, int T)
{
    uint24_t i;
    uint32_t prev = lmin(from);
    for (i = from + 1; i < N; i++) {
        uint32_t L = lmin(i);
        uint32_t tgt = L - L % 1440 + (uint32_t)T;
        if (L >= tgt && prev < tgt) return i;
        prev = L;
    }
    return 0;
}

static void jump_to(int T, const char *name)
{
    char m[44];
    uint24_t i = find_time(st.cur, T);
    if (!i) { sprintf(m, "No later %s in this pack", name); say(m); return; }
    exited = false;
    while (st.cur + 1 < i) {
        step1();
        if (exited) return;
    }
}

/* ------------------------------------------------------------------ chart */
#define CHW 252
#define AXX 254
#define MAXB 252
typedef struct { uint24_t i0, i1; } span_t;
static span_t sp[MAXB];
static candle_t barc[2][MAXB];
static candle_t *bar = barc[0];
/* cache: spans/bars only rebuilt when the replay position or timeframe/zoom changes */
static uint24_t c_cur;
static uint16_t c_tf;
static uint8_t c_zoom, c_ok;
static uint8_t nb;

static void build_spans(void)
{
    uint16_t P = tfm;
    uint8_t want = (uint8_t)(CHW / CELL[st.zoom]);
    uint8_t k = 0, j;
    int32_t i = (int32_t)st.cur;
    if (want > MAXB) want = MAXB;
    while (k < want && i >= 0) {
        uint24_t e = (uint24_t)i, s = e;
        if (P > 1) {
            uint32_t b = bkt(e);
            while (s > 0 && bkt(s - 1) == b) s--;
        }
        sp[k].i0 = s; sp[k].i1 = e;
        k++;
        i = (int32_t)s - 1;
    }
    nb = k;
    for (j = 0; j < k / 2; j++) { span_t t = sp[j]; sp[j] = sp[k - 1 - j]; sp[k - 1 - j] = t; }
}

static void agg(uint8_t s)
{
    uint8_t j;
    bar = barc[s];
    if (c_ok & (1 << s)) return;
    c_ok |= (uint8_t)(1 << s);
    for (j = 0; j < nb; j++) {
        candle_t k, *b = &bar[j];
        uint24_t i;
        rd_candle(s, sp[j].i0, b);
        for (i = sp[j].i0 + 1; i <= sp[j].i1; i++) {
            rd_candle(s, i, &k);
            if (k.h > b->h) b->h = k.h;
            if (k.l < b->l) b->l = k.l;
            b->c = k.c;
        }
    }
}

static int py0, ph, phi, plo;
static int Y(int p)
{
    return py0 + (int)((int32_t)(phi - p) * (ph - 1) / (phi - plo));
}

static void dashed(int y, uint8_t col)
{
    int x;
    if (y <= py0 || y >= py0 + ph) return;
    gfx_SetColor(col);
    for (x = 0; x < CHW; x += 6) gfx_HorizLine_NoClip(x, y, 3);
}

static void axis_tag(int p, int y, uint8_t bg, uint8_t fg)
{
    char b[16];
    fmt_price(b, p);
    if (y < py0 + 4) y = py0 + 4;
    if (y > py0 + ph - 5) y = py0 + ph - 5;
    gfx_SetColor(bg);
    gfx_FillRectangle_NoClip(AXX, y - 4, 66, 9);
    text(b, AXX + 1, y - 3, fg);
}


/* ------------------------------------------------------------------ drawings (ICT tools) */
enum { D_BOX = 1, D_OTE, D_LVL, D_TREND };
typedef struct { uint8_t type, sym; uint24_t i1, i2; int p1, p2; } draw_t;
#define MAXDR 32
static draw_t dr[MAXDR + 1];   /* last slot = live preview while placing */
static uint8_t ndr, nprev;
static bool fvg_on;
static bool curs_on;
static uint8_t curs_s;
static uint24_t curs_i;
static int curs_p;
static bool curs_hide;   /* scale the chart for the cursor but don't draw it (fast-cursor base) */
static bool ov_only;     /* draw_marks: only the cursor and the live preview */
static char hint[48];
static int sch[2], schi[2], sclo[2], spy0[2];
static int frlo[2], frhi[2];   /* cursor prices that leave the price scale unchanged */

static const int16_t FIBR[10] = { 1000, 790, 705, 620, 500, 0, -270, -620, -1000, -2000 };
static const char *FIBL[10] = { "1", ".79", ".705", ".62", ".5", "0", "-.27", "-.62", "-1", "-2" };
static int fibp(const draw_t *d, int16_t r) { return d->p2 + (int)((int32_t)(d->p1 - d->p2) * r / 1000); }

/* bar slot holding candle i: -1 left of view, nb right of view */
static int jof(uint24_t i)
{
    uint8_t j;
    if (!nb || i < sp[0].i0) return -1;
    for (j = 0; j < nb; j++) if (i <= sp[j].i1) return j;
    return nb;
}

static int xof(uint24_t i, uint8_t cell)
{
    int j = jof(i);
    if (j < 0) return -4;
    if (j >= nb) j = nb - 1;
    return j * cell + 1 + BW(cell) / 2;
}

static void hdash(int x0, int y, uint8_t step)
{
    int x;
    for (x = x0; x < CHW; x += step) gfx_HorizLine(x, y, step / 2);
}

/* phase 0 = fills under the candles, 1 = lines/labels/cursor over them */
static void draw_marks(uint8_t s, uint8_t phase, uint8_t cell)
{
    uint8_t n, j;
    gfx_SetClipRegion(0, py0 + 1, CHW, py0 + ph);
    if (phase == 0 && fvg_on && !ov_only) {
        for (j = 2; j < nb; j++) {
            int top, bot, x0 = (j - 1) * cell + 1, x1 = CHW;
            uint8_t k;
            bool bull;
            if (bar[j].l > bar[j - 2].h) { bull = true; bot = bar[j - 2].h; top = bar[j].l; }
            else if (bar[j].h < bar[j - 2].l) { bull = false; top = bar[j - 2].l; bot = bar[j].h; }
            else continue;
            for (k = j + 1; k < nb; k++)
                if (bull ? bar[k].l <= bot : bar[k].h >= top) { x1 = k * cell + 1 + BW(cell) / 2; break; }
            gfx_SetColor(bull ? C_FVGU : C_FVGD);
            gfx_FillRectangle(x0, Y(top), x1 - x0, Y(bot) - Y(top) + 1);
        }
    }
    if (phase == 1) gfx_SetTextConfig(gfx_text_clip);
    for (n = ov_only ? ndr : 0; n < ndr + nprev; n++) {
        const draw_t *d = &dr[n];
        int xa, xb, ya, yb, t;
        if (d->sym != s) continue;
        xa = xof(d->i1, cell); xb = xof(d->i2, cell);
        ya = Y(d->p1); yb = Y(d->p2);
        if (d->type == D_TREND) {
            if (phase) { gfx_SetColor(C_WHITE); gfx_Line(xa, ya, xb, yb); }
            continue;
        }
        if (xb < xa) xa = xb;
        if (yb < ya) { t = ya; ya = yb; yb = t; }
        if (d->type == D_BOX) {
            gfx_SetColor(phase ? C_BLUE : C_BOXF);
            if (phase) gfx_Rectangle(xa, ya, CHW - xa + 2, yb - ya + 1);
            else gfx_FillRectangle(xa, ya, CHW - xa, yb - ya + 1);
        } else if (d->type == D_LVL) {
            if (phase) { gfx_SetColor(C_ORG); gfx_HorizLine(xa, ya, CHW - xa); }
        } else if (d->type == D_OTE) {
            if (!phase) {
                int y1 = Y(fibp(d, 620)), y2 = Y(fibp(d, 790));
                if (y2 < y1) { t = y1; y1 = y2; y2 = t; }
                gfx_SetColor(C_OTEF);
                gfx_FillRectangle(xa, y1, CHW - xa, y2 - y1 + 1);
            } else {
                int lasty = -100;
                uint8_t r;
                for (r = 0; r < 10; r++) {
                    int y = Y(fibp(d, FIBR[r]));
                    uint8_t col = FIBR[r] == 1000 || FIBR[r] == 0 ? C_DIM : FIBR[r] == 500 ? C_TEXT : FIBR[r] > 0 ? C_YEL : C_ORG;
                    gfx_SetColor(col);
                    if (FIBR[r] == 705 || FIBR[r] == 0 || FIBR[r] == 1000) gfx_HorizLine(xa, y, CHW - xa);
                    else hdash(xa, y, 4);
                    if (y - lasty >= 9 || lasty - y >= 9) {
                        int w = (int)gfx_GetStringWidth(FIBL[r]);
                        gfx_SetColor(C_BG);
                        gfx_FillRectangle(CHW - w - 3, y - 4, w + 2, 9);
                        text(FIBL[r], CHW - w - 2, y - 3, col);
                        lasty = y;
                    }
                }
            }
        }
    }
    if (phase == 1 && curs_on && curs_s == s && !curs_hide) {
        int x = xof(curs_i, cell), y = Y(curs_p), t;
        gfx_SetColor(C_WHITE);
        for (t = py0 + 1; t < py0 + ph; t += 3) gfx_VertLine(x, t, 1);
        for (t = 0; t < CHW; t += 3) gfx_HorizLine(t, y, 1);
        gfx_Rectangle(x - 2, y - 2, 5, 5);
    }
    gfx_SetClipRegion(0, 0, 320, 240);
    gfx_SetTextConfig(gfx_text_noclip);
    if (phase == 1 && curs_on && curs_s == s && !curs_hide) axis_tag(curs_p, Y(curs_p), C_WHITE, C_BLACK);
}

static const int NICE[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000 };

static void draw_pane(uint8_t s, int y0, int h, bool mark)
{
    uint8_t j, cell = CELL[st.zoom], bw = BW(cell);
    int hi = -1, lo = 0x7FFFFF, step, p, pad;
    char b[16];
    bool lines = pos.on && pos.sym == s;

    agg(s);
    for (j = 0; j < nb; j++) {
        if (bar[j].h > hi) hi = bar[j].h;
        if (bar[j].l < lo) lo = bar[j].l;
    }
    if (lines) {
        int a = pos.stop < pos.tgt ? pos.stop : pos.tgt, z = pos.stop < pos.tgt ? pos.tgt : pos.stop;
        if (z > hi) hi = z;
        if (a < lo) lo = a;
    }
    {
        /* range the cursor can move in without changing the scale */
        int fl = lo, fh = hi;
        if (vsc != 4 && nb) {
            int d = hi - lo, m = bar[nb - 1].c;
            int32_t hf = (int32_t)(d + 2 * (d / 16 + 2)) * VSC[vsc] / 200;
            if (hf < 4) hf = 4;
            if (m - (int)hf + 2 > fl) fl = m - (int)hf + 2;
            if (m + (int)hf - 2 < fh) fh = m + (int)hf - 2;
        }
        frlo[s] = fl; frhi[s] = fh;
    }
    if (curs_on && curs_s == s) {
        if (curs_p > hi) hi = curs_p;
        if (curs_p < lo) lo = curs_p;
    }
    pad = (hi - lo) / 16 + 2;
    hi += pad; lo -= pad;
    if (vsc != 4 && nb) {
        /* manual price scale, centred on the last close */
        int mid = bar[nb - 1].c;
        int32_t half = (int32_t)(hi - lo) * VSC[vsc] / 200;
        if (half < 4) half = 4;
        hi = mid + (int)half; lo = mid - (int)half;
        if (curs_on && curs_s == s) {
            if (curs_p > hi - 2) hi = curs_p + 2;
            if (curs_p < lo + 2) lo = curs_p - 2;
        }
    }
    py0 = y0; ph = h; phi = hi; plo = lo;
    sch[s] = h; schi[s] = hi; sclo[s] = lo; spy0[s] = y0;

    /* grid: nice step in points, at most ~5 lines */
    for (j = 0; j < sizeof NICE / sizeof NICE[0] - 1; j++)
        if ((hi - lo) / (NICE[j] * 4) <= 5) break;
    step = NICE[j] * 4;
    for (p = (lo / step + 1) * step; p < hi; p += step) {
        int y = Y(p);
        gfx_SetColor(C_GRID);
        gfx_HorizLine_NoClip(0, y, CHW);
        if (y > y0 + 4 && y < y0 + h - 5) {
            sprintf(b, "%d", p >> 2);
            text(b, AXX + 1, y - 3, C_DIM);
        }
    }

    draw_marks(s, 0, cell);

    /* day separators (18:00 NY session start) and bars */
    for (j = 0; j < nb; j++) {
        candle_t *k = &bar[j];
        int x0 = j * cell + 1, top, bot;
        uint8_t col = k->c >= k->o ? C_UP : C_DN;
        if (j > 0 && (lmin(sp[j].i0) + 360) / 1440 != (lmin(sp[j - 1].i0) + 360) / 1440) {
            int y;
            gfx_SetColor(C_DAY);
            for (y = y0; y < y0 + h; y += 4) gfx_VertLine_NoClip(x0 - 1, y, 2);
        }
        if (nnw) {
            /* red-folder news released inside this bar: red dotted line + flag on top */
            uint32_t m0 = umin(sp[j].i0);
            uint32_t m1 = j + 1 < nb ? umin(sp[j + 1].i0) : umin(sp[j].i1) + 1;
            uint16_t q = nw_at(m0);
            if (q < nnw && NW_MIN(q) < m1) {
                int y, xc = x0 + bw / 2;
                gfx_SetColor(C_DN);
                for (y = y0 + 12; y < y0 + h; y += 3) gfx_SetPixel(xc, y);
                gfx_FillRectangle_NoClip(xc - 2, y0 + 11, 5, 4);
            }
        }
        gfx_SetColor(col);
        gfx_SetClipRegion(0, y0 + 1, CHW, y0 + h);
        gfx_VertLine(x0 + bw / 2, Y(k->h), Y(k->l) - Y(k->h) + 1);
        top = Y(k->c > k->o ? k->c : k->o);
        bot = Y(k->c > k->o ? k->o : k->c);
        gfx_FillRectangle(x0, top, bw, bot - top + 1);
        gfx_SetClipRegion(0, 0, 320, 240);
    }

    draw_marks(s, 1, cell);

    if (lines) {
        dashed(Y(pos.entry), C_BLUE);
        dashed(Y(pos.stop), C_DN);
        dashed(Y(pos.tgt), C_UP);
        axis_tag(pos.stop, Y(pos.stop), C_DN, C_WHITE);
        axis_tag(pos.tgt, Y(pos.tgt), C_UP, C_BLACK);
        axis_tag(pos.entry, Y(pos.entry), C_BLUE, C_WHITE);
    }
    if (nb) axis_tag(bar[nb - 1].c, Y(bar[nb - 1].c), C_YEL, C_BLACK);

    /* pane label */
    gfx_SetColor(C_BG);
    gfx_FillRectangle_NoClip(1, y0 + 1, 26, 9);
    text(SYM[s], 3, y0 + 2, mark ? C_YEL : C_TEXT);
    if (mark) text("*", 20, y0 + 2, C_YEL);

    /* next red-folder event within 24h (top pane only) */
    if (nnw && y0 == 22) {
        uint32_t now = umin(st.cur);
        uint16_t q = nw_at(now + 1);
        if (q < nnw && NW_MIN(q) - now <= 1440) {
            uint32_t lm = (uint32_t)((int32_t)NW_MIN(q) + SEG_OFF(seg_of(st.cur)));
            uint32_t left = NW_MIN(q) - now;
            int mins = (int)(lm % 1440), w;
            char nb_[48];
            if (left < 60) sprintf(nb_, "NEWS %02d:%02d %s in %lum", mins / 60, mins % 60, NW_LAB(q), (unsigned long)left);
            else sprintf(nb_, "NEWS %s %02d:%02d %s", WDAY[(lm / 1440 + 4) % 7], mins / 60, mins % 60, NW_LAB(q));
            w = (int)gfx_GetStringWidth(nb_);
            if (w > CHW - 32) w = CHW - 32;
            gfx_SetColor(C_DN);
            gfx_FillRectangle_NoClip(29, y0 + 1, w + 4, 9);
            gfx_SetTextConfig(gfx_text_clip);
            gfx_SetClipRegion(29, y0, 29 + w + 3, y0 + 10);
            text(nb_, 31, y0 + 2, C_WHITE);
            gfx_SetClipRegion(0, 0, 320, 240);
            gfx_SetTextConfig(gfx_text_noclip);
        }
    }
}

static void draw_status(void)
{
    char a[48], b[16], c[16], d[16];
    candle_t k;
    int32_t pnl;

    gfx_SetColor(C_BAR);
    gfx_FillRectangle_NoClip(0, 0, 320, 21);
    gfx_FillRectangle_NoClip(0, 217, 320, 23);

    /* line 1: symbol / tf / time / play */
    fmt_time(b, lmin(st.cur));
    fmt_tf(c);
    sprintf(a, "%s %s  %s", st.view == 2 ? "NQ+ES" : SYM[st.view], c, b);
    text(a, 2, 2, C_WHITE);
    if (playing) sprintf(a, "PLAY %u", st.speed + 1);
    else strcpy(a, "PAUSE");
    text(a, 318 - (int)gfx_GetStringWidth(a), 2, playing ? C_UP : C_DIM);

    /* line 2: prices of the current (possibly partial) bar */
    if (st.view == 2) {
        rd_candle(0, st.cur, &k); fmt_price(b, k.c);
        rd_candle(1, st.cur, &k); fmt_price(c, k.c);
        sprintf(a, "NQ %s   ES %s", b, c);
    } else {
        candle_t *x = &bar[nb ? nb - 1 : 0]; /* bar[] holds the pane just drawn */
        fmt_price(b, x->h); fmt_price(c, x->l); fmt_price(d, x->c);
        sprintf(a, "H %s L %s C %s", b, c, d);
    }
    if (curs_on && hint[0]) {
        gfx_SetColor(C_BAR);
        gfx_FillRectangle_NoClip(0, 11, 320, 10);
        text(hint, 2, 12, C_YEL);
    } else text(a, 2, 12, C_TEXT);

    /* bottom line 1: message / position / flat summary */
    if (msg[0] && (int32_t)(msg_until - clock()) > 0) {
        text(msg, 2, 219, C_YEL);
    } else if (pos.on) {
        rd_candle(pos.sym, st.cur, &k);
        pnl = (int32_t)(k.c - pos.entry) * pos.side * pos.qty * TVC[pos.sym][pos.micro];
        fmt_price(b, pos.entry);
        fmt_money(c, pnl);
        fmt_r(d, (int32_t)(k.c - pos.entry) * pos.side * 100 / (pos.side > 0 ? pos.entry - pos.stop : pos.stop - pos.entry));
        sprintf(a, "%s %u %s @%s ", pos.side > 0 ? "LONG" : "SHORT", pos.qty, CNAME[pos.sym][pos.micro], b);
        text(a, 2, 219, pos.side > 0 ? C_UP : C_DN);
        sprintf(a, "%s %s", c, d);
        text(a, 318 - (int)gfx_GetStringWidth(a), 219, pnl >= 0 ? C_UP : C_DN);
    } else {
        uint16_t t;
        int32_t net = 0;
        for (t = 0; t < st.ntr; t++) net += trade_cents(&tr[t]);
        fmt_pts(b, st.stopT[st.tsym]);
        fmt_pts(c, st.tgtT[st.tsym]);
        sprintf(a, "Flat %s S%s T%s x%d", CNAME[st.tsym][st.micro], b, c, qty_for(st.tsym));
        text(a, 2, 219, C_DIM);
        fmt_money(d, net);
        sprintf(a, "Net %s", d);
        text(a, 318 - (int)gfx_GetStringWidth(a), 219, net >= 0 ? C_UP : C_DN);
    }

    /* bottom line 2: F-key labels under Y= WINDOW ZOOM TRACE GRAPH */
    {
        static const char *F[5] = { "VIEW", "JUMP", "RISK", "LOG", "HELP" };
        uint8_t f;
        for (f = 0; f < 5; f++) {
            gfx_SetColor(C_GRID);
            gfx_FillRectangle_NoClip(f * 64 + 2, 229, 60, 11);
            text(F[f], f * 64 + 32 - (int)gfx_GetStringWidth(F[f]) / 2, 231, C_TEXT);
        }
    }
}

static void render_core(void);
static void render(void)
{
    render_core();
    gfx_SwapDraw();
}

static void render_core(void)
{
    gfx_FillScreen(C_BG);
    gfx_SetColor(C_GRID);
    gfx_VertLine_NoClip(CHW + 1, 22, 194);
    if (st.cur != c_cur || tfm != c_tf || st.zoom != c_zoom) {
        build_spans();
        c_cur = st.cur; c_tf = tfm; c_zoom = st.zoom; c_ok = 0;
    }
    if (st.view == 2) {
        draw_pane(0, 22, 96, st.tsym == 0);
        gfx_SetColor(C_DAY);
        gfx_HorizLine_NoClip(0, 119, 320);
        draw_pane(1, 120, 96, st.tsym == 1);
    } else {
        draw_pane(st.view, 22, 194, false);
    }
    draw_status();
}

/* ------------------------------------------------------------------ fast cursor */
/* The chart without the cursor stays in the back buffer; moving the cursor only
   copies the strips it covered back to the screen and draws it again there. */
static int ov_x, ov_y, ov_s;
static bool ov_big, ov_have;

static void blit_rows(int y0, int y1)
{
    if (y0 < 0) y0 = 0;
    if (y1 > 239) y1 = 239;
    if (y1 >= y0) gfx_BlitRectangle(gfx_buffer, 0, (uint8_t)y0, 320, y1 - y0 + 1);
}

static void render_base(void)
{
    uint8_t np = nprev;
    curs_hide = true; nprev = 0;
    render_core();
    curs_hide = false; nprev = np;
    gfx_BlitBuffer();
    ov_have = false;
}

static void draw_overlay(uint8_t s)
{
    uint8_t cell = CELL[st.zoom];
    int x, y, x0, x1, t;
    gfx_SetDrawScreen();
    /* erase the last cursor / preview */
    if (ov_have) {
        int top = spy0[ov_s], bot = spy0[ov_s] + sch[ov_s];
        if (ov_big) blit_rows(top, bot);
        else {
            x0 = ov_x - 2; x1 = ov_x + 2;
            if (x0 < 0) x0 = 0;
            if (x1 > CHW) x1 = CHW;
            if (x1 >= x0) gfx_BlitRectangle(gfx_buffer, x0, (uint8_t)top, x1 - x0 + 1, bot - top + 1);
            t = ov_y < top + 4 ? top + 4 : ov_y > bot - 6 ? bot - 6 : ov_y;
            blit_rows(t - 5, t + 5);
            blit_rows(ov_y - 3, ov_y + 3);
        }
    }
    py0 = spy0[s]; ph = sch[s]; phi = schi[s]; plo = sclo[s];
    ov_only = true;
    draw_marks(s, 1, cell);
    ov_only = false;
    x = xof(curs_i, cell); y = Y(curs_p);
    ov_x = x; ov_y = y; ov_s = s; ov_big = nprev != 0; ov_have = true;
    gfx_SetColor(C_BAR);
    gfx_FillRectangle_NoClip(0, 11, 320, 10);
    text(hint, 2, 12, C_YEL);
    gfx_SetDrawBuffer();
}

/* ------------------------------------------------------------------ dialogs */
static uint8_t wait_key(void)
{
    uint8_t k;
    while (!(k = os_GetCSC())) ;
    return k;
}

static void panel(int x, int y, int w, int h, const char *title)
{
    gfx_SetColor(C_BAR);
    gfx_FillRectangle_NoClip(x, y, w, h);
    gfx_SetColor(C_DIM);
    gfx_Rectangle_NoClip(x, y, w, h);
    gfx_SetColor(C_SEL);
    gfx_FillRectangle_NoClip(x + 1, y + 1, w - 2, 11);
    text(title, x + 4, y + 3, C_WHITE);
}

static void jump_menu(void)
{
    static const int T[7] = { 1080, 0, 120, 510, 570, 810, 1190 };
    static const char *L[6] = { "18:00 Globex open", "00:00 Midnight", "02:00 London",
                                "08:30 NY data", "09:30 NY open", "13:30 NY PM" };
    static const char *NM[7] = { "18:00", "00:00", "02:00", "08:30", "09:30", "13:30", "19:50" };
    char b[32];
    uint8_t i, k;
    render(); /* fresh frame in front buffer */
    gfx_SetDrawScreen();
    panel(60, 44, 200, 144, "Jump to next session open");
    for (i = 0; i < 6; i++) {
        sprintf(b, "%u  %s", i + 1, L[i]);
        text(b, 70, 66 + i * 12, C_TEXT);
    }
    text("0  Start of pack", 70, 66 + 6 * 12, C_TEXT);
    text(nnw ? "7  Next red-folder news" : "7  (no news for this pack)", 70, 66 + 7 * 12, nnw ? C_DN : C_DIM);
    text("8  19:50 Asia killzone", 70, 66 + 8 * 12, C_TEXT);
    text("clear  cancel", 70, 66 + 9 * 12 + 4, C_DIM);
    gfx_SetDrawBuffer();
    k = wait_key();
    switch (k) {
        case sk_1: i = 0; break;
        case sk_2: i = 1; break;
        case sk_3: i = 2; break;
        case sk_4: i = 3; break;
        case sk_5: i = 4; break;
        case sk_6: i = 5; break;
        case sk_8: i = 6; break;
        case sk_0:
            if (pos.on) say("Close the trade first");
            else st.cur = 0;
            return;
        case sk_7: {
            /* stop on the last candle before the next red-folder release */
            uint16_t q = nnw ? nw_at(umin(st.cur) + 1) : 0;
            uint32_t M;
            if (!nnw || q >= nnw) { say("No later red-folder news"); return; }
            M = NW_MIN(q);
            if (st.cur + 1 < N && umin(st.cur + 1) >= M) q = nw_at(M + 1); /* already right before it: go to the one after */
            if (q >= nnw) { say("No later red-folder news"); return; }
            M = NW_MIN(q);
            playing = false;
            exited = false;
            while (st.cur + 1 < N && umin(st.cur + 1) < M) {
                step1();
                if (exited) return;
            }
            newshit = 0;
            sprintf(b, "Next: %s", NW_LAB(q));
            say(b);
            return;
        }
        default: return;
    }
    playing = false;
    jump_to(T[i], NM[i]);
}

/* numeric field editor for the risk screen */
static bool edit_num(char *buf, uint8_t key)
{
    uint8_t n = (uint8_t)strlen(buf);
    static const uint8_t DK[10] = { sk_0, sk_1, sk_2, sk_3, sk_4, sk_5, sk_6, sk_7, sk_8, sk_9 };
    uint8_t d;
    for (d = 0; d < 10; d++)
        if (key == DK[d]) { if (n < 7) { buf[n] = (char)('0' + d); buf[n + 1] = 0; } return true; }
    if (key == sk_DecPnt) { if (n < 7 && !strchr(buf, '.')) { buf[n] = '.'; buf[n + 1] = 0; } return true; }
    if (key == sk_Del) { if (n) buf[n - 1] = 0; return true; }
    return false;
}

/* "12.5" -> 1250 (hundredths) */
static int32_t parse100(const char *s)
{
    int32_t w = 0, f = 0;
    uint8_t fd = 0;
    bool dot = false;
    for (; *s; s++) {
        if (*s == '.') { dot = true; continue; }
        if (!dot) w = w * 10 + (*s - '0');
        else if (fd < 2) { f = f * 10 + (*s - '0'); fd++; }
    }
    if (fd == 1) f *= 10;
    return w * 100 + f;
}

static void risk_menu(void)
{
    static const char *L[6] = { "NQ stop (pts)", "NQ target (pts)", "ES stop (pts)", "ES target (pts)", "Risk per trade $", "Contracts" };
    uint8_t sel = 0, k, i;
    char buf[10] = "";
    char b[48], v[16];
    for (;;) {
        gfx_SetDrawScreen();
        panel(20, 30, 280, 170, "Risk & sizing");
        for (i = 0; i < 6; i++) {
            int y = 48 + i * 14;
            if (i == sel) { gfx_SetColor(C_SEL); gfx_FillRectangle_NoClip(24, y - 2, 272, 12); }
            text(L[i], 30, y, C_TEXT);
            if (i == sel && buf[0]) strcpy(v, buf);
            else if (i < 4) fmt_pts(v, i == 0 ? st.stopT[0] : i == 1 ? st.tgtT[0] : i == 2 ? st.stopT[1] : st.tgtT[1]);
            else if (i == 4) sprintf(v, "%lu", (unsigned long)st.risk);
            else strcpy(v, st.micro ? "Micro (MNQ/MES)" : "Full (NQ/ES)");
            text(v, 170, y, i == sel && buf[0] ? C_YEL : C_WHITE);
        }
        for (i = 0; i < 2; i++) {
            int q = qty_for(i);
            fmt_money(v, (int32_t)q * st.stopT[i] * TVC[i][st.micro]);
            sprintf(b, "%s: %d x %s = %s risk", SYM[i], q, CNAME[i][st.micro], v + 1);
            text(b, 30, 136 + i * 12, q ? C_DIM : C_DN);
        }
        text("$/pt: NQ 20 MNQ 2 ES 50 MES 5", 30, 160, C_DIM);
        text("digits . del: edit  enter: set", 30, 172, C_DIM);
        text("up/down: field  clear: done", 30, 184, C_DIM);
        gfx_SetDrawBuffer();
        k = wait_key();
        if (sel < 5 && edit_num(buf, k)) continue;
        if (k == sk_Enter || k == sk_Up || k == sk_Down || k == sk_Clear) {
            if (buf[0]) {
                int32_t h = parse100(buf);
                if (sel < 4) {
                    int t = (int)((h + 12) / 25);
                    if (t < 1) t = 1;
                    if (t > 8000) t = 8000;
                    if (sel == 0) st.stopT[0] = t; else if (sel == 1) st.tgtT[0] = t;
                    else if (sel == 2) st.stopT[1] = t; else st.tgtT[1] = t;
                } else if (sel == 4) {
                    h /= 100;
                    st.risk = (uint24_t)(h < 1 ? 1 : h > 999999 ? 999999 : h);
                }
                buf[0] = 0;
            } else if (k == sk_Enter && sel == 5) st.micro ^= 1;
            if (k == sk_Up) sel = sel ? sel - 1 : 5;
            if (k == sk_Down) sel = sel < 5 ? sel + 1 : 0;
            if (k == sk_Clear) return;
        }
    }
}

static void log_screen(void)
{
    int top = 0;
    uint8_t k, confirm = 0;
    for (;;) {
        char a[48], b[16], c[16], d[16];
        uint16_t i, wins = 0;
        int32_t net = 0, gw = 0, gl = 0, rs = 0;
        int y;
        for (i = 0; i < st.ntr; i++) {
            int32_t p = trade_cents(&tr[i]);
            net += p; rs += trade_r100(&tr[i]);
            if (p > 0) { wins++; gw += p; } else gl -= p;
        }
        gfx_SetDrawScreen();
        gfx_FillScreen(C_BG);
        gfx_SetColor(C_BAR);
        gfx_FillRectangle_NoClip(0, 0, 320, 44);
        sprintf(a, "Trade log - %s %s", tag, label);
        text(a, 2, 2, C_WHITE);
        fmt_money(b, net);
        sprintf(a, "Trades %u  Win %u%%  Net %s", st.ntr, st.ntr ? (unsigned)(wins * 100u / st.ntr) : 0u, b);
        text(a, 2, 14, net >= 0 ? C_UP : C_DN);
        fmt_r(c, rs);
        fmt_r(d, st.ntr ? rs / st.ntr : 0);
        if (gl > 0) sprintf(b, "%ld.%02ld", (long)(gw / gl), (long)(gw * 100 / gl % 100));
        else strcpy(b, st.ntr ? "inf" : "-");
        sprintf(a, "Total %s  Avg %s  PF %s", c, d, b);
        text(a, 2, 26, C_TEXT);

        y = 48;
        if (!st.ntr) text("No trades yet. 2nd=buy, alpha=sell.", 2, y, C_DIM);
        for (i = (uint16_t)top; i < st.ntr && y < 216; i++) {
            const trade_t *t = &tr[st.ntr - 1 - i]; /* newest first */
            int32_t p = trade_cents(t);
            fmt_price(b, t->entry);
            fmt_money(c, p);
            fmt_r(d, trade_r100(t));
            sprintf(a, "%3u %c %u%s %s %c %s %s", st.ntr - i, t->side > 0 ? 'L' : 'S', t->qty, CNAME[t->sym][t->micro],
                    b, t->why, c, d);
            text(a, 2, y, p > 0 ? C_UP : p < 0 ? C_DN : C_TEXT);
            fmt_time(b, lmin(t->ei));
            fmt_time(c, lmin(t->xi));
            fmt_price(d, t->exitp);
            sprintf(a, "  %s > %s  x %s", b + 4, c + 4, d);
            text(a, 2, y + 10, C_DIM);
            y += 22;
        }
        gfx_SetColor(C_BAR);
        gfx_FillRectangle_NoClip(0, 228, 320, 12);
        text(confirm ? "Press del again to erase ALL trades" : "up/dn scroll  del: erase log  clear: back", 2, 230,
             confirm ? C_DN : C_DIM);
        gfx_SetDrawBuffer();
        k = wait_key();
        if (k == sk_Clear) return;
        if (k == sk_Down && top + 7 < st.ntr) top++;
        if (k == sk_Up && top > 0) top--;
        if (k == sk_Del) {
            if (confirm) { st.ntr = 0; top = 0; confirm = 0; }
            else confirm = 1;
        } else confirm = 0;
    }
}

static void help_screen(void)
{
    static const char *H[] = {
        "right / left  step one bar fwd / back",
        ".             step one minute",
        "enter         play / pause",
        "up / down     play speed",
        "15 enter      timeframe (2nd=h alpha=D)",
        "+ - ( ) 0     zoom, price scale, auto",
        "2nd / alpha   BUY / SELL market",
        "del           close position",
        "mode          trade NQ or ES (split)",
        "y=   VIEW     NQ / ES / split SMT",
        "window JUMP   session opens",
        "zoom RISK     stop, target, $ risk",
        "trace LOG     trades and stats",
        "clear         save and exit",
        "window 7      next red-folder news",
        "x (times)     DRAW box OTE level FVG",
        "x,T,0,n       CURSOR on/off (see prices)",
        "Stop is checked before target on",
        "every 1m candle. Fill = bar close.",
    };
    uint8_t i;
    gfx_SetDrawScreen();
    gfx_FillScreen(C_BG);
    text("GrayReplays - keys", 2, 2, C_YEL);
    for (i = 0; i < sizeof H / sizeof H[0]; i++) text(H[i], 2, 14 + i * 11, C_TEXT);
    text("any key: back", 2, 230, C_DIM);
    gfx_SetDrawBuffer();
    wait_key();
}

/* ------------------------------------------------------------------ save / load */
static void save_name(char *nm) { sprintf(nm, "GS%s", tag); }

static void save_session(void)
{
    char nm[9];
    uint8_t h;
    save_name(nm);
    ti_Delete(nm);
    h = ti_Open(nm, "w");
    if (!h) return;
    memcpy(st.magic, "GRSV", 4);
    ti_Write(&st, sizeof st, 1, h);
    if (st.ntr) ti_Write(tr, sizeof(trade_t), st.ntr, h);
    ti_Write("GRDR", 4, 1, h);
    ti_Write(&fvg_on, 1, 1, h);
    ti_Write(&ndr, 1, 1, h);
    if (ndr) ti_Write(dr, sizeof(draw_t), ndr, h);
    ti_Write("GRTF", 4, 1, h);
    ti_Write(&tfm, 2, 1, h);
    ti_Close(h);
}

static bool load_session(void)
{
    char nm[9];
    uint8_t h;
    save_t t;
    bool ok = false;
    save_name(nm);
    h = ti_Open(nm, "r");
    if (!h) return false;
    if (ti_Read(&t, sizeof t, 1, h) == 1 && !memcmp(t.magic, "GRSV", 4) && t.cur < N && t.ntr <= MAXTR) {
        st = t;
        if (st.zoom >= NZOOM) st.zoom = 3;
        c_tf = 0;
        tfm = TFMIN[st.tf < 4 ? st.tf : 0];
        ok = ti_Read(tr, sizeof(trade_t), st.ntr, h) == st.ntr;
        if (!ok) st.ntr = 0;
        else {
            char m[4];
            uint8_t f, n;
            if (ti_Read(m, 4, 1, h) == 1 && !memcmp(m, "GRDR", 4) && ti_Read(&f, 1, 1, h) == 1 &&
                ti_Read(&n, 1, 1, h) == 1 && n <= MAXDR && (!n || ti_Read(dr, sizeof(draw_t), n, h) == n)) {
                fvg_on = f; ndr = n;
                if (ti_Read(m, 4, 1, h) == 1 && !memcmp(m, "GRTF", 4)) {
                    uint16_t v;
                    if (ti_Read(&v, 2, 1, h) == 1 && v >= 1 && v <= 1440) tfm = v;
                }
            }
        }
        ok = true;
    }
    ti_Close(h);
    return ok;
}

static void archive_save(void)
{
    char nm[9];
    uint8_t h;
    save_name(nm);
    h = ti_Open(nm, "r");
    if (h) { ti_SetArchiveStatus(true, h); ti_Close(h); }
}

static void defaults(void)
{
    uint24_t i;
    memset(&st, 0, sizeof st);
    ndr = 0; fvg_on = false;
    st.tf = 0; st.view = 0; st.tsym = 0; st.zoom = 3; vsc = 4; c_tf = 0; tfm = 1; st.speed = 1; st.micro = 0;
    st.stopT[0] = 20 * 4; st.tgtT[0] = 40 * 4;
    st.stopT[1] = 5 * 4;  st.tgtT[1] = 10 * 4;
    st.risk = 500;
    i = find_time(0, 570);
    st.cur = i ? i - 1 : (N > 120 ? 120 : N - 1);
}

static void news_say(void)
{
    char m[44];
    sprintf(m, "RED NEWS: %s", NW_LAB(newshit - 1));
    say(m);
    newshit = 0;
}


/* ------------------------------------------------------------------ draw mode */
static const char *TOOLN[5] = { "", "Box", "OTE", "Level", "Trend" };

/* hint line for the cursor-only mode: the bar under the cursor */
static void inspect_hint(uint8_t s, int j)
{
    char t[20], h[12], l[12], c[12];
    candle_t *x;
    if (j < 0 || j >= nb) { strcpy(hint, "Cursor: arrows  clear=exit"); return; }
    x = &barc[s][j];
    fmt_time(t, lmin(sp[j].i0));
    fmt_price(h, x->h); fmt_price(l, x->l); fmt_price(c, x->c);
    sprintf(hint, "%s H%s L%s C%s", t + 10, h, l, c);
}

/* move a cursor over the bars and drop 1 or 2 points; true if a drawing was added.
   tool 0 = plain cursor (look at bars and prices, nothing is drawn). */
static bool place(uint8_t tool, uint8_t s)
{
    uint8_t pts = tool == D_LVL ? 1 : 2, got = 0, held = 0, k;
    clock_t t0 = 0, t1 = 0;
    draw_t *d = &dr[ndr];
    candle_t c;
    bool ok = false, base = false, base_in = false;
    rd_candle(s, st.cur, &c);
    curs_on = true; curs_s = s; curs_i = st.cur; curs_p = c.c;
    d->type = tool; d->sym = s;
    for (;;) {
        uint8_t ar;
        int j;
        bool in;
        if (got) { d->i2 = curs_i; d->p2 = curs_p; nprev = 1; }
        if (tool) sprintf(hint, "%s pt%u: arrows 2nd=hi alpha=lo enter", TOOLN[tool], got + 1);
        /* redraw the whole chart only when the price scale has to change */
        in = curs_p >= frlo[s] && curs_p <= frhi[s];
        if (!base || !base_in || !in) {
            render_base();
            base = true;
            base_in = curs_p >= frlo[s] && curs_p <= frhi[s];
        }
        if (!tool) {
            j = jof(curs_i);
            inspect_hint(s, j >= nb ? nb - 1 : j);
        }
        draw_overlay(s);
        /* wait for a key; arrows repeat ~30x a second while held */
        for (;;) {
            clock_t now;
            kb_Scan();
            ar = kb_Data[7] & (kb_Up | kb_Down | kb_Left | kb_Right);
            k = os_GetCSC();
            if (k == sk_Up || k == sk_Down || k == sk_Left || k == sk_Right) k = 0;
            now = clock();
            if (ar) {
                if (ar != held) { held = ar; t0 = t1 = now; break; }
                if ((clock_t)(now - t0) > CLOCKS_PER_SEC / 4 && (clock_t)(now - t1) >= CLOCKS_PER_SEC / 30) { t1 = now; break; }
            } else held = 0;
            if (k) { ar = 0; break; }
        }
        j = jof(curs_i);
        if (j >= nb) j = nb - 1;
        if (ar & (kb_Up | kb_Down)) {
            int stp = (schi[s] - sclo[s]) * 2 / (sch[s] ? sch[s] : 1);
            if (stp < 1) stp = 1;
            if ((clock_t)(clock() - t0) > CLOCKS_PER_SEC * 6 / 5) stp *= 3;   /* held: go faster */
            curs_p += (ar & kb_Up) ? stp : -stp;
        }
        if ((ar & kb_Left) && j > 0) curs_i = sp[j - 1].i0;
        if ((ar & kb_Right) && j + 1 < nb) curs_i = sp[j + 1].i0;
        if (ar) continue;
        base = false;   /* any other key: redraw everything next time */
        switch (k) {
            case sk_2nd: case sk_Alpha:
                if (j >= 0) curs_p = k == sk_2nd ? barc[s][j].h : barc[s][j].l;
                break;
            case sk_Add: if (st.zoom < NZOOM - 1) st.zoom++; break;
            case sk_Sub: if (st.zoom > 0) st.zoom--; break;
            case sk_LParen: if (vsc > 0) vsc--; break;
            case sk_RParen: if (vsc < NVSC - 1) vsc++; break;
            case sk_0: vsc = 4; break;
            case sk_1: tfm = 1; break;
            case sk_2: tfm = 5; break;
            case sk_3: tfm = 15; break;
            case sk_4: tfm = 60; break;
            case sk_Mode:
                /* split view: hop the cursor to the other chart */
                if (!tool && st.view == 2) {
                    s ^= 1; curs_s = s; d->sym = s;
                    rd_candle(s, curs_i, &c); curs_p = c.c;
                }
                break;
            case sk_Enter:
                if (!tool) break;
                if (!got) {
                    d->i1 = curs_i; d->p1 = curs_p; got = 1;
                    if (pts == 1) { d->i2 = curs_i; d->p2 = curs_p; ok = true; }
                } else ok = true;
                break;
            case sk_Clear: case sk_Mul: case sk_GraphVar: goto out;
            default: break;
        }
        if (ok) { ndr++; break; }
    }
out:
    curs_on = false; nprev = 0; hint[0] = 0;
    return ok;
}

static void draw_mode(void)
{
    char b[40];
    uint8_t k, tool, s = st.view == 2 ? st.tsym : st.view;
    playing = false;
    render();
    gfx_SetDrawScreen();
    panel(20, 40, 280, 150, "Draw - ICT tools");
    text("1  Box / zone (OB, FVG, range)", 28, 56, C_TEXT);
    text("2  OTE fib: swing start, then end", 28, 68, C_YEL);
    text("3  Level line  (PDH, PDL, EQ)", 28, 80, C_ORG);
    text("4  Trend line", 28, 92, C_TEXT);
    text(fvg_on ? "5  Auto FVGs: ON" : "5  Auto FVGs: OFF", 28, 104, fvg_on ? C_UP : C_TEXT);
    text("6  Undo last drawing", 28, 116, C_TEXT);
    text("7  Delete all drawings", 28, 128, C_TEXT);
    sprintf(b, "%u/%u drawings   clear: back", ndr, MAXDR);
    text(b, 28, 176, C_DIM);
    text("OTE zone .62-.79  tgts -.27/-1", 28, 152, C_DIM);
    gfx_SetDrawBuffer();
    k = wait_key();
    switch (k) {
        case sk_1: tool = D_BOX; break;
        case sk_2: tool = D_OTE; break;
        case sk_3: tool = D_LVL; break;
        case sk_4: tool = D_TREND; break;
        case sk_5: fvg_on = !fvg_on; say(fvg_on ? "Auto FVGs on" : "Auto FVGs off"); return;
        case sk_6: if (ndr) { ndr--; say("Removed last drawing"); } return;
        case sk_7: ndr = 0; say("All drawings deleted"); return;
        default: return;
    }
    if (ndr >= MAXDR) { say("32 drawings max - undo some"); return; }
    if (place(tool, s)) { sprintf(b, "%s added (x then 6 = undo)", TOOLN[tool]); say(b); }
}


/* ------------------------------------------------------------------ timeframe popup (type 15, enter) */
static int8_t digit(uint8_t k)
{
    switch (k) {
        case sk_0: return 0; case sk_1: return 1; case sk_2: return 2; case sk_3: return 3; case sk_4: return 4;
        case sk_5: return 5; case sk_6: return 6; case sk_7: return 7; case sk_8: return 8; case sk_9: return 9;
        default: return -1;
    }
}

static void tf_popup(uint8_t d)
{
    static const char *U[3] = { "min", "hour", "day" };
    static const uint16_t MUL[3] = { 1, 60, 1440 };
    uint16_t v = d;
    uint8_t unit = 0, k;
    char b[24];
    render();
    gfx_SetDrawScreen();
    for (;;) {
        int8_t g;
        panel(70, 76, 180, 72, "Timeframe");
        sprintf(b, "%u %s", v, U[unit]);
        gfx_SetTextScale(2, 2);
        text(b, 80, 94, C_YEL);
        gfx_SetTextScale(1, 1);
        text("enter: go   del: back", 80, 116, C_TEXT);
        text("2nd: hours  alpha: day", 80, 128, C_DIM);
        k = wait_key();
        g = digit(k);
        if (g >= 0) { if (v < 1000) v = (uint16_t)(v * 10 + g); continue; }
        if (k == sk_Del) { v /= 10; if (!v) break; continue; }
        if (k == sk_2nd) { unit = unit == 1 ? 0 : 1; continue; }
        if (k == sk_Alpha) { unit = unit == 2 ? 0 : 2; continue; }
        if (k == sk_Enter) {
            uint32_t m = (uint32_t)v * MUL[unit];
            if (!m || m > 1440) say("Max timeframe is 1 day");
            else { tfm = (uint16_t)m; playing = false; }
        }
        break;
    }
    gfx_SetDrawBuffer();
}

/* ------------------------------------------------------------------ replay loop */
static void replay(void)
{
    bool dirty = true;
    clock_t last = clock();
    msg[0] = 0;
    playing = false;
    for (;;) {
        uint8_t k;
        if (dirty) { render(); dirty = false; }
        k = os_GetCSC();
        if (!k) {
            if (playing && (clock_t)(clock() - last) >= (clock_t)SPDMS[st.speed] * CLOCKS_PER_SEC / 1000) {
                uint8_t n;
                last = clock();
                exited = false;
                newshit = 0;
                for (n = 0; n < SPDN[st.speed] && playing; n++) {
                    if (!step1()) break;
                    if (exited) { playing = false; break; }
                    if (newshit) { playing = false; break; }
                }
                if (newshit && !exited) news_say();
                dirty = true;
            } else if (msg[0] && (int32_t)(msg_until - clock()) <= 0) {
                msg[0] = 0;
                dirty = true;
            }
            continue;
        }
        dirty = true;
        switch (k) {
            case sk_Right: playing = false; newshit = 0; exited = false; step_bar(); if (newshit && !exited) news_say(); break;
            case sk_Left: playing = false; step_back(); break;
            case sk_DecPnt: playing = false; newshit = 0; exited = false; step1(); if (newshit && !exited) news_say(); break;
            case sk_Enter: playing = !playing; last = clock(); break;
            case sk_Up: if (st.speed < 4) st.speed++; break;
            case sk_Down: if (st.speed > 0) st.speed--; break;
            case sk_Add: if (st.zoom < NZOOM - 1) st.zoom++; break;
            case sk_Sub: if (st.zoom > 0) st.zoom--; break;
            case sk_LParen: if (vsc > 0) vsc--; break;
            case sk_RParen: if (vsc < NVSC - 1) vsc++; break;
            case sk_0: vsc = 4; say("Price scale: auto"); break;
            case sk_2nd: open_pos(1); break;
            case sk_Alpha: open_pos(-1); break;
            case sk_Del:
                if (pos.on) { candle_t c; rd_candle(pos.sym, st.cur, &c); close_pos(c.c, 'M'); }
                break;
            case sk_Mode:
                if (st.view == 2) { st.tsym ^= 1; say(st.tsym ? "Orders go to ES" : "Orders go to NQ"); }
                break;
            case sk_Yequ:
                st.view = (uint8_t)((st.view + 1) % 3);
                if (st.view < 2) st.tsym = st.view;
                break;
            case sk_Window: jump_menu(); break;
            case sk_Mul: draw_mode(); break;
            case sk_GraphVar: playing = false; place(0, st.view == 2 ? st.tsym : st.view); break;
            case sk_Zoom: playing = false; risk_menu(); break;
            case sk_Trace: playing = false; log_screen(); break;
            case sk_Graph: playing = false; help_screen(); break;
            case sk_Clear:
                gfx_SetDrawScreen();
                panel(90, 100, 140, 30, "Saving...");
                text("one sec", 126, 116, C_TEXT);
                gfx_SetDrawBuffer();
                save_session();
                return;
            default: {
                int8_t g = digit(k);
                if (g > 0) tf_popup((uint8_t)g);
                else dirty = false;
                break;
            }
        }
    }
}

/* ------------------------------------------------------------------ title */
#define MAXPK 12
static char pk[MAXPK][9];
static char pklabel[MAXPK][25];

static uint8_t scan_packs(void)
{
    void *vat = NULL;
    char *nm;
    uint8_t n = 0;
    while (n < MAXPK && (nm = ti_Detect(&vat, "GRPK"))) {
        const uint8_t *p;
        strncpy(pk[n], nm, 8); pk[n][8] = 0;
        p = open_ptr(pk[n]);
        if (p) { memcpy(pklabel[n], p + 26, 24); pklabel[n][24] = 0; } else pklabel[n][0] = 0;
        n++;
    }
    return n;
}

static void draw_title(uint8_t n, uint8_t sel, const char *err)
{
    uint8_t i;
    char b[48];
    gfx_SetDrawScreen();
    gfx_FillScreen(C_BG);
    /* little candle logo */
    gfx_SetColor(C_UP);
    gfx_VertLine_NoClip(124, 14, 30); gfx_FillRectangle_NoClip(121, 20, 7, 16);
    gfx_SetColor(C_DN);
    gfx_VertLine_NoClip(136, 22, 26); gfx_FillRectangle_NoClip(133, 26, 7, 14);
    gfx_SetColor(C_UP);
    gfx_VertLine_NoClip(148, 10, 28); gfx_FillRectangle_NoClip(145, 14, 7, 18);
    gfx_SetColor(C_DN);
    gfx_VertLine_NoClip(160, 18, 22); gfx_FillRectangle_NoClip(157, 22, 7, 10);
    gfx_SetColor(C_UP);
    gfx_VertLine_NoClip(172, 6, 30); gfx_FillRectangle_NoClip(169, 8, 7, 22);
    gfx_SetColor(C_UP);
    gfx_VertLine_NoClip(184, 2, 26); gfx_FillRectangle_NoClip(181, 4, 7, 16);
    gfx_SetTextScale(3, 3);
    text_c("GrayReplays", 56, C_WHITE);
    gfx_SetTextScale(1, 1);
    text_c("NQ / ES bar replay  -  TI-84 Plus CE", 86, C_DIM);

    gfx_SetColor(C_GRID);
    gfx_HorizLine_NoClip(20, 102, 280);
    if (!n) {
        text_c("No data packs found.", 120, C_YEL);
        text_c("Make them on the PC with grpack.py and", 140, C_TEXT);
        text_c("send GH*, GN*, GE* appvars to Archive.", 152, C_TEXT);
    } else {
        text("Choose a data pack:", 24, 108, C_TEXT);
        for (i = 0; i < n; i++) {
            int y = 122 + i * 12;
            if (y > 206) break;
            if (i == sel) { gfx_SetColor(C_SEL); gfx_FillRectangle_NoClip(20, y - 2, 280, 12); }
            sprintf(b, "%-6s %s", pk[i] + 2, pklabel[i]);
            text(b, 28, y, i == sel ? C_WHITE : C_TEXT);
        }
    }
    if (err && err[0]) text_c(err, 210, C_DN);
    text_c(n ? "enter: open   graph: keys   clear: quit" : "clear: quit", 228, C_DIM);
}

int main(void)
{
    uint8_t n, sel = 0, k;
    bool any = false;
    gfx_Begin();
    set_palette();
    gfx_SetMonospaceFont(8);
    gfx_SetTextConfig(gfx_text_clip);
    gfx_SetTextTransparentColor(255);
    gfx_SetTextBGColor(255);
    errmsg[0] = 0;
    for (;;) {
        n = scan_packs();
        if (sel >= n) sel = 0;
        draw_title(n, sel, errmsg);
        k = wait_key();
        if (k == sk_Clear) break;
        if (k == sk_Graph) { help_screen(); continue; }
        if (!n) continue;
        if (k == sk_Up) sel = sel ? sel - 1 : n - 1;
        else if (k == sk_Down) sel = sel + 1 < n ? sel + 1 : 0;
        else if (k == sk_Enter) {
            errmsg[0] = 0;
            if (!load_pack(pk[sel])) continue;
            defaults();
            {
                save_t keep = st;
                if (load_session()) {
                    gfx_SetDrawScreen();
                    panel(50, 90, 220, 50, "Saved session found");
                    text("enter: resume   del: start new", 58, 112, C_TEXT);
                    k = wait_key();
                    if (k == sk_Del) { st = keep; ndr = 0; fvg_on = false; }
                    else if (k != sk_Enter) continue;
                }
            }
            gfx_SetDrawBuffer();
            replay();
            any = true;
            gfx_SetDrawScreen();
            gfx_SetTextScale(1, 1);
        }
    }
    gfx_End();
    if (any) {
        os_ClrHome();
        os_PutStrFull("Saving to Archive...");
        /* archive save files so a RAM reset does not lose the trade log */
        void *vat = NULL;
        char *nm;
        uint8_t m = 0, i;
        while (m < MAXPK && (nm = ti_Detect(&vat, "GRSV"))) {
            strncpy(pk[m], nm, 8); pk[m][8] = 0;
            if (pk[m][0] == 'G' && pk[m][1] == 'S') m++;
        }
        for (i = 0; i < m; i++) { memcpy(tag, pk[i] + 2, 7); archive_save(); }
        os_ClrHome();
    }
    return 0;
}
