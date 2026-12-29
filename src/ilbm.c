/* ilbm.c - writes a Snap as an IFF ILBM: up to 8 bitplanes with a palette,
 * or 24 bitplanes for hi- and truecolour screens. */
#include "amiclip.h"
#include <dos/dos.h>

#define BUFSIZE 8192
typedef struct { BPTR f; UBYTE *buf; ULONG n, total; BOOL bad; LONG err; } Out;

static void flush(Out *o)
{
    if (o->n && !o->bad && Write(o->f, o->buf, (LONG)o->n) != (LONG)o->n) { o->bad = TRUE; o->err = IoErr(); }
    o->n = 0;
}
static void put(Out *o, const void *d, ULONG len)
{
    const UBYTE *p = (const UBYTE *)d;
    o->total += len;
    while (len--) { if (o->n == BUFSIZE) flush(o); o->buf[o->n++] = *p++; }
}
static void put1(Out *o, UBYTE v) { put(o, &v, 1); }
static void put2(Out *o, UWORD v) { put(o, &v, 2); }
static void put4(Out *o, ULONG v) { put(o, &v, 4); }

/* ByteRun1 */
static void pack(Out *o, const UBYTE *p, LONG n)
{
    while (n > 0) {
        LONG run = 1, lit;
        while (run < n && run < 128 && p[run] == p[0]) run++;
        if (run >= 3 || run == n) {
            if (run == 1) { put1(o, 0); put1(o, p[0]); }
            else { put1(o, (UBYTE)(257 - run)); put1(o, p[0]); }
            p += run; n -= run;
            continue;
        }
        for (lit = 1; lit < n && lit < 128; lit++)
            if (lit + 2 < n && p[lit] == p[lit + 1] && p[lit] == p[lit + 2]) break;
        put1(o, (UBYTE)(lit - 1)); put(o, p, (ULONG)lit);
        p += lit; n -= lit;
    }
}

BOOL ilbm_save(Snap *s, const char *path)
{
    BOOL tc = s->kind == SNAP_TRUE;
    ULONG rb = ((s->w + 15UL) >> 4) << 1, planes = tc ? 24 : s->depth, p, body;
    UBYTE *row = (UBYTE *)mem_alloc((ULONG)s->w * (tc ? 3 : 1) + 32), *pl = (UBYTE *)mem_alloc(rb);
    LONG x, y;
    ULONG size[1];
    Out o;
    memset(&o, 0, sizeof(o));
    o.buf = (UBYTE *)mem_alloc(BUFSIZE);
    if (!row || !pl || !o.buf) { o.err = ERROR_NO_FREE_STORE; goto done; }
    if (!(o.f = Open((STRPTR)path, MODE_NEWFILE))) { o.err = IoErr(); goto done; }

    put(&o, "FORM\0\0\0\0ILBMBMHD", 16); put4(&o, 20);
    put2(&o, (UWORD)s->w); put2(&o, (UWORD)s->h); put4(&o, 0);
    put1(&o, (UBYTE)planes); put1(&o, 0); put1(&o, 1); put1(&o, 0);
    put2(&o, 0); put1(&o, (UBYTE)s->xasp); put1(&o, (UBYTE)s->yasp);
    put2(&o, (UWORD)s->w); put2(&o, (UWORD)s->h);
    if (!tc) {
        ULONG n = s->ncol * 3UL;
        put(&o, "CMAP", 4); put4(&o, n); put(&o, s->pal, n);
        if (n & 1) put1(&o, 0);
        if (s->modeid) { put(&o, "CAMG", 4); put4(&o, 4); put4(&o, s->modeid); }
    }
    put(&o, "BODY\0\0\0\0", 8);
    body = o.total;
    for (y = 0; y < s->h && !o.bad; y++) {
        snap_row(s, y, row);
        for (p = 0; p < planes; p++) {
            const UBYTE *q = tc ? row + (p >> 3) : row;
            UBYTE bit = (UBYTE)(1 << (p & 7)), m = 0x80, v = 0, *d = pl;
            LONG step = tc ? 3 : 1;
            memset(pl, 0, rb);
            for (x = 0; x < s->w; x++, q += step) {
                if (*q & bit) v |= m;
                if (!(m >>= 1)) { *d++ = v; v = 0; m = 0x80; }
            }
            if (m != 0x80) *d = v;
            pack(&o, pl, (LONG)rb);
        }
    }
    body = o.total - body;
    if (body & 1) put1(&o, 0);
    flush(&o);
    /* the two sizes that were not known before */
    if (!o.bad) {
        size[0] = o.total - 8;
        if (Seek(o.f, 4, OFFSET_BEGINNING) < 0 || Write(o.f, size, 4) != 4) { o.bad = TRUE; o.err = IoErr(); }
        size[0] = body;
        if (!o.bad && (Seek(o.f, (LONG)(o.total - body - (body & 1) - 4), OFFSET_BEGINNING) < 0 || Write(o.f, size, 4) != 4)) {
            o.bad = TRUE; o.err = IoErr();
        }
    }
    if (!Close(o.f) && !o.bad) { o.bad = TRUE; o.err = IoErr(); }
    if (o.bad) DeleteFile((STRPTR)path);         /* half a picture is none */
    else o.err = 0;
done:
    mem_free(row); mem_free(pl); mem_free(o.buf);
    SetIoErr(o.err);
    return o.err == 0;
}
