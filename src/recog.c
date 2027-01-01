/*
 * recog.c - finds characters in pixels.
 *
 * Text on an Amiga screen is an exact copy of the font's own pixels, so this
 * is not guesswork: a character is where all its pixels have one colour and
 * no other pixel of its cell has that colour.  Each column of the picture is
 * kept as one number (a bit per row); a character is then a short row of
 * numbers to compare, whatever its width - proportional fonts cost nothing
 * extra.  Moving down one row is a shift per column.
 */
#include "amiclip.h"

typedef struct {
    UBYTE ch, w;                                 /* w: columns with ink, from first to last */
    BYTE  lead;                                  /* from the pen position to the first of them */
    UBYTE weak;                                  /* a dot, dash or quote: may be a part of anything */
    UWORD ink, col;                              /* pixels; first column in RFont.a/b */
    WORD  adv, next;                             /* to the next pen position; hash chain */
    UBYTE same[3];                               /* other characters that look like this */
} Glyph;

typedef struct {
    UWORD  h, base, space, n;
    ULONG  ma, mb, ua, ub;                       /* rows of the font; the underline's row */
    ULONG *a, *b;
    WORD   hash[256];
    Glyph  g[256];
} RFont;

typedef struct { WORD x, y; UWORD line; UBYTE g, font; } Match;
typedef struct { WORD y, base; ULONG first; UWORD n, row; UBYTE font, strong; LONG score; } Line;

typedef struct {
    Image *im;
    RFont **f;
    LONG   nf;
    Match *m; ULONG nm, maxm;
    Line  *l; ULONG nl, maxl;
    BOOL   full;
    UBYTE *occ;                                  /* a bit per pixel: belongs to a character */
    UBYTE  done[12];                             /* this colour is explained */
} Work;

static UBYTE hashv(ULONG a, ULONG b) { a ^= b; a ^= a >> 16; return (UBYTE)(a ^ (a >> 8)); }

static BOOL upper(UBYTE c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7); }
static BOOL lower(UBYTE c) { return (c >= 'a' && c <= 'z') || (c >= 0xDF && c != 0xF7); }
static BOOL digit(UBYTE c) { return c >= '0' && c <= '9'; }

/* ---- the font as columns -------------------------------------------------- */
static void font_free(RFont *r) { if (r) { mem_free(r->a); mem_free(r->b); mem_free(r); } }

/* smear: 0, or how far graphics.library shifts the second copy for bold. */
static RFont *font_make(struct TextFont *tf, UWORD smear)
{
    RFont *r = (RFont *)mem_alloc(sizeof(RFont));
    const UWORD *loc = (const UWORD *)tf->tf_CharLoc;
    const WORD *spc = (const WORD *)tf->tf_CharSpace, *krn = (const WORD *)tf->tf_CharKern;
    ULONG total = 0, used = 0;
    LONG c, i, y, x;
    if (!r) return NULL;
    r->h = tf->tf_YSize; r->base = tf->tf_Baseline;
    if (r->h > 32) { r->ma = ~0UL; r->mb = r->h == 64 ? ~0UL : ~0UL << (64 - r->h); }
    else r->ma = r->h == 32 ? ~0UL : ~0UL << (32 - r->h);
    y = r->base + 1;
    if (y < r->h) { if (y < 32) r->ua = 0x80000000UL >> y; else r->ub = 0x80000000UL >> (y - 32); }
    r->space = tf->tf_XSize;
    if (tf->tf_LoChar <= 32 && tf->tf_HiChar >= 32 && spc)
        r->space = (UWORD)(spc[32 - tf->tf_LoChar] + (krn ? krn[32 - tf->tf_LoChar] : 0));
    if ((WORD)r->space < 1) r->space = tf->tf_XSize ? tf->tf_XSize : 1;
    for (i = 0; i < 256; i++) r->hash[i] = -1;
    for (c = 33; c < 256; c++)
        if (c >= tf->tf_LoChar && c <= tf->tf_HiChar) total += loc[(c - tf->tf_LoChar) * 2 + 1] + smear;
    if (total > 60000) { mem_free(r); return NULL; }
    r->a = (ULONG *)mem_alloc((total + 1) * 4);
    r->b = (ULONG *)mem_alloc((total + 1) * 4);
    if (!r->a || !r->b) { font_free(r); return NULL; }

    for (c = 33; c < 256; c++) {
        Glyph *g = &r->g[r->n];
        ULONG *a = r->a + used, *b = r->b + used, off, w, first, last, ink = 0;
        ULONG rows = 0, rowsb = 0;
        UBYTE k;
        if (c < tf->tf_LoChar || c > tf->tf_HiChar || (c > 126 && c < 161)) continue;
        i = c - tf->tf_LoChar;
        off = loc[i * 2]; w = loc[i * 2 + 1];
        if (!w || w > 200) continue;
        /* Row by row, up to 16 pixels at a time, and only the set ones. */
        for (y = 0; y < r->h; y++) {
            const UBYTE *p = (const UBYTE *)tf->tf_CharData + y * tf->tf_Modulo + (off >> 3);
            ULONG *to = y < 32 ? a : b, bit = 0x80000000UL >> (y & 31), at = off & 7;
            for (x = 0; x < (LONG)w; x += 16) {
                UWORD v = (UWORD)((((ULONG)p[0] << 16) | ((ULONG)p[1] << 8) | p[2]) >> (8 - at));
                LONG n = (LONG)w - x, q = x;
                if (n < 16) v &= (UWORD)(0xffff << (16 - n));
                for (; v; v <<= 1, q++) if (v & 0x8000) { to[q] |= bit; ink++; }
                p += 2;
            }
        }
        for (x = 0; x < (LONG)w; x++) { rows |= a[x]; rowsb |= b[x]; }
        if (!ink) continue;
        if (smear) {
            for (x = 0; x < smear; x++) a[w + x] = b[w + x] = 0;
            w += smear;
            for (x = (LONG)w - 1; x >= smear; x--) { a[x] |= a[x - smear]; b[x] |= b[x - smear]; }
        }
        for (first = 0; !a[first] && !b[first]; first++) ;
        for (last = w - 1; !a[last] && !b[last]; last--) ;
        w = last - first + 1;
        if (first) { memmove(a, a + first, w * 4); memmove(b, b + first, w * 4); }
        k = hashv(a[0], b[0]);
        for (i = r->hash[k]; i >= 0; i = r->g[i].next) {     /* the same picture as another character? */
            Glyph *o = &r->g[i];
            if (o->w == w && o->ink == ink && !memcmp(r->a + o->col, a, w * 4) && !memcmp(r->b + o->col, b, w * 4)) break;
        }
        if (i >= 0) {
            for (x = 0; x < 3; x++) if (!r->g[i].same[x]) { r->g[i].same[x] = (UBYTE)c; break; }
            memset(a, 0, (w + first) * 4); memset(b, 0, (w + first) * 4);
            continue;
        }
        i = c - tf->tf_LoChar;
        g->ch = (UBYTE)c; g->w = (UBYTE)w; g->ink = (UWORD)ink; g->col = (UWORD)used;
        g->lead = (BYTE)((krn ? krn[i] : 0) + (LONG)first);
        g->adv = (WORD)(spc ? spc[i] + (krn ? krn[i] : 0) : tf->tf_XSize);
        for (y = 0, x = 0; x < 32; x++) { y += (rows >> x) & 1; y += (rowsb >> x) & 1; }
        g->weak = ink < 6 || w < 3 || y < (r->h + 4) / 3;
        g->next = r->hash[k];
        r->hash[k] = (WORD)r->n;
        /* what the trimmed columns left behind */
        for (x = w; x < (LONG)(w + first); x++) a[x] = b[x] = 0;
        used += w;
        r->n++;
    }
    if (!r->n) { font_free(r); return NULL; }
    return r;
}

/* ---- one row position, one colour, one font ------------------------------- */
static LONG find(RFont *r, const ULONG *A, const ULONG *B, LONG x, LONG w)
{
    LONG best = -1, bw = 0, i, k;
    for (i = r->hash[hashv(A[x] & r->ma, B[x] & r->mb)]; i >= 0; i = r->g[i].next) {
        const Glyph *g = &r->g[i];
        const ULONG *a = r->a + g->col, *b = r->b + g->col;
        if (g->w <= bw || x + g->w > w) continue;
        for (k = 0; k < g->w; k++) if ((A[x + k] & r->ma) != a[k] || (B[x + k] & r->mb) != b[k]) break;
        if (k == g->w) { best = i; bw = g->w; }
    }
    return best;
}

/* The same for underlined text: the underline's row does not count. */
static LONG find_ul(RFont *r, const ULONG *A, const ULONG *B, LONG x, LONG w, BOOL weak)
{
    LONG best = -1, bw = 0, i, k;
    ULONG ma = r->ma & ~r->ua, mb = r->mb & ~r->ub;
    for (i = 0; i < r->n; i++) {
        const Glyph *g = &r->g[i];
        const ULONG *a = r->a + g->col, *b = r->b + g->col;
        if ((g->weak && !weak) || g->w <= bw || x + g->w > w) continue;
        for (k = 0; k < g->w; k++)
            if ((A[x + k] & ma) != (a[k] & ma) || (B[x + k] & mb) != (b[k] & mb)) break;
        if (k == g->w) { best = i; bw = g->w; }
    }
    return best;
}

/* Two characters that share columns, as proportional fonts have them ("j).
 * Returns the first one, *g2 the second and *x2 its place. */
static LONG find_pair(RFont *r, const ULONG *A, const ULONG *B, LONG x, LONG w, LONG *g2, LONG *x2)
{
    LONG i, j, k, o;
    for (i = r->hash[hashv(A[x] & r->ma, B[x] & r->mb)]; i >= 0; i = r->g[i].next) {
        const Glyph *g = &r->g[i];
        const ULONG *a = r->a + g->col, *b = r->b + g->col;
        if (g->w < 2 || x + g->w >= w) continue;
        for (k = 0; k < g->w; k++) if ((A[x + k] & r->ma) != a[k] || (B[x + k] & r->mb) != b[k]) break;
        o = g->w - k;                            /* the shared columns */
        if (o < 1 || o > 4) continue;
        for (; k < g->w; k++) if ((A[x + k] & a[k]) != a[k] || (B[x + k] & b[k]) != b[k]) break;
        if (k < g->w) continue;
        for (; o <= 4 && o < g->w; o++) for (j = 0; j < r->n; j++) {
            const Glyph *h = &r->g[j];
            const ULONG *c = r->a + h->col, *d = r->b + h->col;
            LONG at = x + g->w - o;
            if (h->w <= o || at + h->w > w || (g->ink < 6 && h->ink < 6)) continue;
            for (k = 0; k < h->w; k++) {
                ULONG p = c[k], q = d[k];
                if (k < o) { p |= a[g->w - o + k]; q |= b[g->w - o + k]; }
                if ((A[at + k] & r->ma) != p || (B[at + k] & r->mb) != q) break;
            }
            if (k == h->w) { *g2 = j; *x2 = at; return i; }
        }
    }
    return -1;
}

static BOOL add_match(Work *k, LONG x, LONG y, LONG g, LONG fi)
{
    Match *m;
    if (k->nm >= k->maxm) { k->full = TRUE; return FALSE; }
    m = &k->m[k->nm++];
    m->x = (WORD)x; m->y = (WORD)y; m->g = (UBYTE)g; m->font = (UBYTE)fi; m->line = (UWORD)k->nl;
    return TRUE;
}

/* At least four pixels of a line where an underline would be. */
static BOOL underline(RFont *r, const ULONG *A, const ULONG *B, LONG x, LONG w)
{
    LONG i;
    if (x + 4 > w) return FALSE;
    for (i = 1; i < 4; i++) if (!((A[x + i] & r->ua) | (B[x + i] & r->ub))) return FALSE;
    return TRUE;
}

/* Two or more touching dashes or underscores may be the edge of a gadget: then
 * there is a corner at an end, a pixel that is not the background's. */
static void drop_edge(Work *k, RFont *r, ULONG chain)
{
    const Image *im = k->im;
    const Match *a, *b;
    const Glyph *g;
    const UBYTE *p;
    ULONG i;
    LONG row, x1;
    if (k->nm < chain + 2) return;
    for (i = chain; i < k->nm; i++) if (!r->g[k->m[i].g].weak) return;
    a = &k->m[chain]; b = &k->m[k->nm - 1]; g = &r->g[a->g];
    for (row = 0; row < r->h; row++)
        if (row < 32 ? r->a[g->col] & (0x80000000UL >> row) : r->b[g->col] & (0x80000000UL >> (row - 32))) break;
    row += a->y;
    x1 = b->x + r->g[b->g].w;
    if (row < 1) return;
    p = im->pix + row * im->w;
    if ((a->x > 0 && p[a->x - 1] != p[a->x - im->w]) || (x1 < im->w && p[x1] != p[x1 - 1 - im->w])) k->nm = chain;
}

/* TRUE: this is a line of text, and nothing else. */
static BOOL scan(Work *k, LONG fi, const ULONG *A, const ULONG *B, LONG y, LONG w, BOOL pairs)
{
    RFont *r = k->f[fi];
    LONG x = 0, g, score = 0, strong = 0, unknown = 0, at = -1;
    ULONG first = k->nm, prev = 0, chain = k->nm;       /* chain: touching characters start here */
    BOOL ul = FALSE;                             /* in underlined text */
    ULONG ma = r->ma, mb = r->mb;
    BOOL start = TRUE;                           /* a character can begin here */
    if (k->nl >= k->maxl) { k->full = TRUE; return FALSE; }
    while (x < w) {
        ULONG a, b;
        if (mb) { while (x < w && !((A[x] & ma) | (B[x] & mb))) { x++; start = TRUE; } }
        else {                                   /* most of the time is spent here */
            const ULONG *p = A + x, *e = A + w;
            while (p < e && !(*p & ma)) p++;
            if (p != A + x) { start = TRUE; x = p - A; }
        }
        if (start && x != at) { ul = FALSE; prev = 0; drop_edge(k, r, chain); chain = k->nm; }
        if (x >= w) break;
        a = A[x] & ma; b = B[x] & mb;
        if (start) {
            if (ul && !((a & ~r->ua) | (b & ~r->ub))) { at = ++x; prev = 0; continue; }      /* only the underline */
            g = find(r, A, B, x, w);
            if (g < 0 && (r->ua | r->ub) && ((a & r->ua) | (b & r->ub)) && (ul || underline(r, A, B, x, w))) {
                if (!((a & ~r->ua) | (b & ~r->ub))) { at = ++x; prev = 0; continue; }     /* only the underline */
                g = find_ul(r, A, B, x, w, ul);
                if (g >= 0) ul = TRUE;
            }
            if (g >= 0) {
                if (!add_match(k, x, y, g, fi)) return FALSE;
                prev = k->nm;
                if (!r->g[g].weak) { score += r->g[g].ink; strong++; }
                at = x += r->g[g].w;
                continue;
            }
            if (pairs) {
                LONG g2, x2;
                if ((g = find_pair(r, A, B, x, w, &g2, &x2)) >= 0) {
                    if (!add_match(k, x, y, g, fi) || !add_match(k, x2, y, g2, fi)) return FALSE;
                    prev = k->nm;
                    if (!r->g[g].weak)  { score += r->g[g].ink;  strong++; }
                    if (!r->g[g2].weak) { score += r->g[g2].ink; strong++; }
                    at = x = x2 + r->g[g2].w;
                    continue;
                }
            }
        }
        /* Ink that is no character.  What it touches was none either. */
        if (prev && k->nm == prev) {
            const Glyph *o = &r->g[k->m[k->nm - 1].g];
            if (!o->weak) { score -= o->ink; strong--; }
            k->nm--;
            /* underscores before that: the edge of a gadget */
            while (k->nm > chain && r->g[k->m[k->nm - 1].g].weak) k->nm--;
        }
        prev = 0;
        unknown++;
        start = ul = FALSE;
        for (x++; x < w && ((A[x] & ma) | (B[x] & mb)); x++) ;
    }
    drop_edge(k, r, chain);
    if (k->nm == first) return FALSE;
    /* Something is missing in a line of text: look closer. */
    if (!pairs && strong > 1 && unknown) { k->nm = first; return scan(k, fi, A, B, y, w, TRUE); }
    /* Dots and dashes alone may be a part of any drawing.  One lonely
     * character in a font that the window does not use may be as well. */
    if (!strong || (strong < 2 && fi > 1 && fi < k->nf - 2)) { k->nm = first; return FALSE; }
    {
        Line *l = &k->l[k->nl++];
        l->y = (WORD)y; l->base = (WORD)(y + r->base);
        l->first = first; l->n = (UWORD)(k->nm - first);
        l->font = (UBYTE)fi; l->strong = (UBYTE)(strong > 255 ? 255 : strong);
        l->score = score;
    }
    return strong > 3 && unknown < strong;
}

static BOOL wanted(const Image *im, LONG y, LONG h)
{
    LONG mid = y + h / 2, rm = (im->ry0 + im->ry1) / 2;
    return (mid >= im->ry0 && mid <= im->ry1) || (rm >= y && rm < y + h);
}

/* All fonts from..to over the whole picture.  quick: after a line of text go
 * on below it; right for a page of text, but not for texts side by side. */
static BOOL pass(Work *k, LONG from, LONG to, BOOL quick)
{
    LONG skip[MAXFONTS + 3];
    LONG w0, w1, last;                           /* where the colour is */
    Image *im = k->im;
    LONG w = im->w, h = im->h, c, x, y, i, maxh = 0, minh = 64, ytop, yend;
    ULONG *A = (ULONG *)mem_alloc((ULONG)w * 4 + 4), *B = (ULONG *)mem_alloc((ULONG)w * 4 + 4);
    if (!A || !B) { mem_free(A); mem_free(B); return FALSE; }
    for (i = from; i < to; i++) if (k->f[i]) {
        if (k->f[i]->h > maxh) maxh = k->f[i]->h;
        if (k->f[i]->h < minh) minh = k->f[i]->h;
    }
    ytop = im->ry0 - maxh; if (ytop < 0) ytop = 0;
    yend = im->ry1 + 1; if (yend > h - minh + 1) yend = h - minh + 1;
    for (c = 0; maxh && c < im->ninks && !k->full; c++) {
        UBYTE ink = im->ink[c];
        if (k->done[c]) continue;
        for (i = from; i < to; i++) skip[i] = -1;
        w0 = w; w1 = -1; last = -1000;
        for (y = ytop; y < h && y < yend + maxh; y++) {
            const UBYTE *p = im->pix + y * w;
            for (x = 0; x < w0; x++) if (p[x] == ink) { w0 = x; break; }
            for (x = w - 1; x > w1; x--) if (p[x] == ink) { w1 = x; break; }
        }
        if (w1 < 0) continue;
        w1++;
        memset(A, 0, (ULONG)w * 4);
        memset(B, 0, (ULONG)w * 4);
        /* the columns hold rows y .. y+31, and y+32 .. y+63 */
        for (y = ytop - 64; y < yend && !k->full; y++) {
            const UBYTE *p;
            LONG in = maxh > 32 ? y + 63 : y + 31;
            if (in >= ytop) {
                p = in < h ? im->pix + in * w : NULL;
                if (p) { for (x = w0; x < w1 && p[x] != ink; x++) ; if (x < w1) last = in; else p = NULL; }
                if (last < y - 1) continue;      /* all columns are empty, and stay so */
                if (maxh > 32) for (x = w0; x < w1; x++) {
                    A[x] = (A[x] << 1) | (B[x] >> 31);
                    B[x] <<= 1;
                    if (p && p[x] == ink) B[x] |= 1;
                } else if (p) {
                    ULONG *q = A + w0, *e = A + w1;
                    const UBYTE *o = p + w0;
                    while (q < e) { ULONG v = *q << 1; if (*o++ == ink) v |= 1; *q++ = v; }
                } else {
                    ULONG *q = A + w0, *e = A + w1;
                    while (q < e) *q++ <<= 1;
                }
            }
            if (y < ytop || last < y) continue;
            for (i = from; i < to; i++)
                if (k->f[i] && y >= skip[i] && y + k->f[i]->h <= h && wanted(im, y, k->f[i]->h) &&
                    scan(k, i, A, B, y, w1, FALSE) && quick) skip[i] = y + k->f[i]->h - 1;
        }
    }
    mem_free(A); mem_free(B);
    return TRUE;
}

/* ---- from matches to text --------------------------------------------------- */
static BOOL vowel(UBYTE c)
{
    static const char v[] = "aeiouyAEIOUY";
    const char *p;
    for (p = v; *p; p++) if ((UBYTE)*p == c) return TRUE;
    return c >= 0xC0;
}

/* In many fonts I and l, or O and 0, are the same picture. */
static UBYTE choose(const Glyph *g, UBYTE prev, UBYTE next)
{
    UBYTE all[4], i, n = 0;
    BOOL up = FALSE, lo = FALSE, di = FALSE;
    UBYTE cu = 0, cl = 0, cd = 0;
    all[n++] = g->ch;
    for (i = 0; i < 3 && g->same[i]; i++) all[n++] = g->same[i];
    if (n == 1) return g->ch;
    for (i = 0; i < n; i++) {
        if (upper(all[i]) && !up) { up = TRUE; cu = all[i]; }
        if (lower(all[i]) && !lo) { lo = TRUE; cl = all[i]; }
        if (digit(all[i]) && !di) { di = TRUE; cd = all[i]; }
    }
    if (di && (digit(prev) || digit(next)) && !lower(prev) && !upper(prev)) return cd;
    if (up && lo) {
        if (lower(prev)) return cl;
        if (upper(prev)) return upper(next) || !next || next == ' ' ? cu : cl;
        if (!lower(next)) return cu;             /* alone, or before a capital */
        return vowel(next) || next == cl ? cl : cu;   /* "list", but "Install" */
    }
    if (up && di) return cu;
    return g->ch;
}

/* An index sorted by a key; heap sort, no recursion. */
static void sort(ULONG *ix, ULONG n, const LONG *key)
{
    ULONG s, e, r, c, t;
    if (n < 2) return;
    s = n / 2; e = n;
    for (;;) {
        if (s) t = ix[--s];
        else { if (--e == 0) return; t = ix[e]; ix[e] = ix[0]; if (e == 1) { ix[0] = t; return; } }
        for (r = s, c = 2 * r + 1; c < e; r = c, c = 2 * r + 1) {
            if (c + 1 < e && (key[ix[c]] < key[ix[c + 1]] || (key[ix[c]] == key[ix[c + 1]] && ix[c] < ix[c + 1]))) c++;
            if (!(key[t] < key[ix[c]] || (key[t] == key[ix[c]] && t < ix[c]))) break;
            ix[r] = ix[c];
        }
        ix[r] = t;
    }
}

/* The pixels of a character: are they free, or take them. */
static BOOL ink_of(Work *k, const Match *m, BOOL take)
{
    RFont *r = k->f[m->font];
    const Glyph *g = &r->g[m->g];
    LONG x, y, w = k->im->w;
    for (x = 0; x < g->w; x++) {
        ULONG a = r->a[g->col + x], b = r->b[g->col + x], o = (ULONG)m->y * w + m->x + x;
        for (y = 0; a | b; y++, o += w, a = (a << 1) | (b >> 31), b <<= 1)
            if (a & 0x80000000UL) {
                if (take) k->occ[o >> 3] |= (UBYTE)(0x80 >> (o & 7));
                else if (k->occ[o >> 3] & (0x80 >> (o & 7))) return FALSE;
            }
    }
    return TRUE;
}

/* The best lines first.  A pixel belongs to one character only. */
static BOOL accept(Work *k)
{
    ULONG i, j, *line = (ULONG *)mem_alloc((k->nl + 1) * 4);
    LONG *key = (LONG *)mem_alloc((k->nl + 1) * 4);
    if (!line || !key) { mem_free(line); mem_free(key); return FALSE; }
    memset(k->occ, 0, ((ULONG)k->im->w * k->im->h >> 3) + 1);
    for (i = 0; i < k->nl; i++) { line[i] = i; key[i] = -k->l[i].score; }
    sort(line, k->nl, key);
    for (i = 0; i < k->nl; i++) {
        Line *l = &k->l[line[i]];
        ULONG good = 0;
        for (j = l->first; j < l->first + l->n; j++) {
            Match *m = &k->m[j];
            if (!ink_of(k, m, FALSE)) m->line = 0xffff;
            else {
                m->line = (UWORD)line[i];
                if (!k->f[m->font]->g[m->g].weak) good++;
            }
        }
        for (j = l->first; j < l->first + l->n; j++) {
            Match *m = &k->m[j];
            if (m->line == 0xffff) continue;
            if (!good) m->line = 0xffff; else ink_of(k, m, TRUE);
        }
    }
    mem_free(line); mem_free(key);
    return TRUE;
}

/* In a vertical line of 12 or more: a frame, or a stem of a large letter,
 * and then the rest of the letter tells enough. */
static BOOL upright(const Image *im, LONG y, ULONG o, UBYTE c)
{
    LONG n = 1, i;
    const UBYTE *p = im->pix + o;
    for (i = 1; i < 12 && y - i >= 0 && p[-i * im->w] == c; i++) n++;
    for (i = 1; n < 12 && y + i < im->h && p[i * im->w] == c; i++) n++;
    return n >= 12;
}

/* Colours whose pixels inside the frame are nearly all explained need no
 * search for the other fonts: that is most of the time. */
static BOOL explained(Work *k)
{
    const Image *im = k->im;
    ULONG all[256], used[256];
    LONG x, y, i;
    memset(all, 0, sizeof(all)); memset(used, 0, sizeof(used));
    for (y = im->ry0; y <= im->ry1; y++) {
        ULONG o = (ULONG)y * im->w + im->rx0;
        for (x = im->rx0; x <= im->rx1; ) {
            UBYTE c = im->pix[o];
            LONG run = 1;
            while (x + run <= im->rx1 && im->pix[o + run] == c) run++;
            if (run > 32) { x += run; o += run; continue; }      /* a frame, not a letter */
            for (; run--; x++, o++) {
                if (upright(im, y, o, c)) continue;
                all[c]++;
                if (k->occ[o >> 3] & (0x80 >> (o & 7))) used[c]++;
            }
        }
    }
    for (x = 1, i = 0; i < im->ninks; i++) {
        UBYTE c = im->ink[i];
        k->done[i] = used[c] * 10 >= all[c] * 8 || all[c] - used[c] < 5;
        if (!k->done[i]) x = 0;
    }
    return x != 0;
}

static LONG pen_x(Work *k, const Match *m) { return m->x - k->f[m->font]->g[m->g].lead; }

static BOOL at_pointer(Work *k, const Match *m)
{
    const Image *im = k->im;
    LONG p = pen_x(k, m);
    return im->rx0 >= p - 1 && im->rx0 <= p + k->f[m->font]->g[m->g].adv && im->ry0 >= m->y && im->ry0 < m->y + k->f[m->font]->h;
}

/* For a click: is the word at the pointer read, every pixel of it?  The word
 * ends where there is nothing for the width of a space. */
static BOOL word_read(Work *k)
{
    const Image *im = k->im;
    const Match *m = NULL;
    const RFont *r;
    const Glyph *g;
    LONG x, y, d, gap;
    ULONG i;
    UBYTE c;
    for (i = 0; i < k->nm; i++) if (k->m[i].line != 0xffff && at_pointer(k, &k->m[i])) { m = &k->m[i]; break; }
    if (!m) return FALSE;
    r = k->f[m->font]; g = &r->g[m->g];
    for (y = 0; y < r->h; y++)                   /* its colour, from its first column */
        if (y < 32 ? r->a[g->col] & (0x80000000UL >> y) : r->b[g->col] & (0x80000000UL >> (y - 32))) break;
    c = im->pix[(ULONG)(m->y + y) * im->w + m->x];
    for (d = -1; d <= 1; d += 2)
        for (gap = 0, x = m->x; x >= 0 && x < im->w && gap <= r->space; x += d) {
            gap++;
            for (y = m->y; y < m->y + r->h; y++) {
                ULONG o = (ULONG)y * im->w + x;
                if (im->pix[o] != c) continue;
                if (!(k->occ[o >> 3] & (0x80 >> (o & 7)))) return FALSE;
                gap = 0;
            }
        }
    return TRUE;
}

static char *assemble(Work *k, ULONG *outlen, LONG *err)
{
    Image *im = k->im;
    ULONG n = k->nm, i, j, kept = 0, size, len = 0;
    ULONG most = n > k->nl ? n : k->nl;
    ULONG *ix = (ULONG *)mem_alloc((most + 1) * 4), *line = (ULONG *)mem_alloc((k->nl + 1) * 4);
    LONG *key = (LONG *)mem_alloc((most + 1) * 4);
    char *out = NULL;
    LONG minx = 32767, row, rowbase = 0;

    if (!ix || !line || !key) { *err = MSG_ERR_MEMORY; goto done; }

    /* Lines with nearly the same baseline are one row of text. */
    for (i = 0; i < k->nl; i++) { line[i] = i; key[i] = k->l[i].base; }
    sort(line, k->nl, key);
    for (row = -1, i = 0; i < k->nl; i++) {
        Line *l = &k->l[line[i]];
        for (j = l->first; j < l->first + l->n && k->m[j].line == 0xffff; j++) ;
        if (j == l->first + l->n) { l->row = 0xffff; continue; }
        if (row < 0 || l->base - rowbase > k->f[l->font]->h / 3) { row++; rowbase = l->base; }
        l->row = (UWORD)row;
    }

    /* Which characters are inside the frame? */
    for (i = 0; i < n; i++) {
        Match *m = &k->m[i];
        LONG c;
        if (m->line == 0xffff) continue;
        c = m->x + k->f[m->font]->g[m->g].w / 2;
        if (!im->word && (c < im->rx0 || c > im->rx1)) { m->line = 0xffff; continue; }
        ix[kept++] = i;
    }
    for (i = 0; i < n; i++) key[i] = k->m[i].line == 0xffff ? 0 : ((LONG)k->l[k->m[i].line].row << 16) + k->m[i].x;
    sort(ix, kept, key);

    if (im->word && kept) {                      /* the word at the pointer */
        LONG at = -1;
        ULONG a, b;
        for (i = 0; i < kept; i++) {
            if (at_pointer(k, &k->m[ix[i]])) { at = (LONG)i; break; }
        }
        if (at < 0) { kept = 0; goto text; }
        for (a = b = (ULONG)at; a > 0; a--) {
            Match *m = &k->m[ix[a]], *o = &k->m[ix[a - 1]];
            if (k->l[m->line].row != k->l[o->line].row) break;
            if ((pen_x(k, m) - pen_x(k, o) - k->f[o->font]->g[o->g].adv) * 5 >= k->f[o->font]->space * 3) break;
        }
        for (; b + 1 < kept; b++) {
            Match *o = &k->m[ix[b]], *m = &k->m[ix[b + 1]];
            if (k->l[m->line].row != k->l[o->line].row) break;
            if ((pen_x(k, m) - pen_x(k, o) - k->f[o->font]->g[o->g].adv) * 5 >= k->f[o->font]->space * 3) break;
        }
        for (i = a; i <= b; i++) ix[i - a] = ix[i];
        kept = b - a + 1;
    }
text:
    if (!kept) goto done;
    for (i = 0; i < kept; i++) {                 /* where they are, to show it */
        const Match *m = &k->m[ix[i]];
        const RFont *r = k->f[m->font];
        LONG x0 = pen_x(k, m), x1 = x0 + r->g[m->g].adv - 1, y1 = m->y + r->h - 1;
        if (!i || x0 < im->wx0) im->wx0 = (WORD)x0;
        if (!i || m->y < im->wy0) im->wy0 = m->y;
        if (!i || x1 > im->wx1) im->wx1 = (WORD)x1;
        if (!i || y1 > im->wy1) im->wy1 = (WORD)y1;
    }
    for (i = 0; i < kept; i++) { LONG p = pen_x(k, &k->m[ix[i]]); if (p < minx) minx = p; }

    /* Twice: count, then write. */
    for (size = 0; ; ) {
        const Match *o = NULL;
        len = 0;
        for (i = 0; i < kept; i++) {
            Match *m = &k->m[ix[i]];
            RFont *r = k->f[m->font];
            LONG gap, sp;
            if (o && k->l[o->line].row == k->l[m->line].row)
                gap = pen_x(k, m) - pen_x(k, o) - k->f[o->font]->g[o->g].adv;
            else {
                LONG nl = 1;
                if (o) {
                    nl = (k->l[m->line].base - k->l[o->line].base) / r->h;       /* empty lines */
                    if (nl < 1) nl = 1;
                } else nl = 0;
                while (nl--) { if (out) out[len] = '\n'; len++; }
                gap = pen_x(k, m) - minx;
                o = NULL;
            }
            sp = gap > 0 ? (gap * 5 + r->space * 2) / (r->space * 5) : 0;        /* from 60% of a space on */
            while (sp-- > 0) { if (out) out[len] = ' '; len++; }
            if (out) out[len] = (char)i;         /* the characters come below */
            if (out) {
                const Glyph *g = &r->g[m->g];
                UBYTE pc = len ? (UBYTE)out[len - 1] : 0, nc = 0;
                if (i + 1 < kept) {
                    Match *q = &k->m[ix[i + 1]];
                    if (k->l[q->line].row == k->l[m->line].row &&
                        (pen_x(k, q) - pen_x(k, m) - g->adv) * 5 < r->space * 3) {
                        const Glyph *qg = &k->f[q->font]->g[q->g];
                        nc = qg->same[0] ? 1 : qg->ch;       /* 1: not sure itself */
                    }
                }
                out[len] = (char)choose(g, pc, nc);
            }
            len++;
            o = m;
        }
        if (out) break;
        size = len;
        out = (char *)mem_alloc(size + 1);
        if (!out) { *err = MSG_ERR_MEMORY; break; }
    }
done:
    *outlen = out ? len : 0;
    mem_free(ix); mem_free(line); mem_free(key);
    return out;
}

#define OTHER_FONTS (10 * 50)                    /* ticks */

char *recog(Image *im, struct TextFont **font, LONG nfonts, ULONG *len, LONG *err)
{
    Work k;
    LONG i;
    char *t = NULL;
    memset(&k, 0, sizeof(k));
    *err = 0; *len = 0;
    k.im = im; k.nf = nfonts;
    k.maxm = (ULONG)im->w * im->h / 24 + 500;
    if (k.maxm > 60000) k.maxm = 60000;
    k.maxl = (ULONG)im->h * 12 + 100;
    if (k.maxl > 12000) k.maxl = 12000;
    k.f = (RFont **)mem_alloc((nfonts + 3) * sizeof(RFont *));
    k.occ = (UBYTE *)mem_alloc(((ULONG)im->w * im->h >> 3) + 2);
    k.m = (Match *)mem_alloc(k.maxm * sizeof(Match));
    k.l = (Line *)mem_alloc(k.maxl * sizeof(Line));
    if (!k.f || !k.m || !k.l || !k.occ) *err = MSG_ERR_MEMORY;
    else {
        /* Font 0 is the window's, 1 the screen's; they get a second place, at
         * the end of the table, for bold.  Stop when all is explained. */
        LONG own = nfonts < 2 ? nfonts : 2, step;
        BOOL ok = TRUE, all = FALSE;
        struct DateStamp d0, d;
        k.nf = nfonts + own;
        for (step = 0; ok && !all && step < own + 2 + nfonts - own; step++) {
            LONG from, to;
            /* Borders and arrows are never explained.  With text found, do not
             * try a memory full of other fonts on them for minutes. */
            if (step == own + 2) DateStamp(&d0);
            else if (step > own + 2 && k.nm) {
                DateStamp(&d);
                if ((d.ds_Days - d0.ds_Days) * 1440 * 3000 + (d.ds_Minute - d0.ds_Minute) * 3000 + d.ds_Tick - d0.ds_Tick > OTHER_FONTS) break;
            }
            if (step < own) { from = step; to = step + 1; k.f[from] = font_make(font[from], 0); }
            else if (step == own) { from = 0; to = own; }                  /* again, and thoroughly */
            else if (step == own + 1) {
                from = nfonts; to = k.nf;
                for (i = 0; i < own; i++) k.f[nfonts + i] = font_make(font[i], font[i]->tf_BoldSmear ? font[i]->tf_BoldSmear : 1);
            } else { from = step - 2; to = from + 1; k.f[from] = font_make(font[from], 0); }
            ok = pass(&k, from, to, step < own) && accept(&k);
            if (ok) all = im->word ? word_read(&k) : explained(&k);
            TIMEIT("  step");
        }
        if (!ok) *err = MSG_ERR_MEMORY;
        else t = assemble(&k, len, err);
        for (i = 0; i < nfonts + own; i++) font_free(k.f[i]);
    }
    mem_free(k.f); mem_free(k.m); mem_free(k.l); mem_free(k.occ);
    return t;
}
