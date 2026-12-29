/*
 * grab.c - takes a copy of a part of a screen and reads its pixels.
 *
 * Native screens are read from the bitplanes.  8-bit RTG screens go through
 * graphics.library, hi- and truecolour ones through cybergraphics.library,
 * which CyberGraphX has and Picasso96 provides as well.
 */
#include "amiclip.h"
#include <graphics/displayinfo.h>
#include <graphics/view.h>

struct Library *CyberGfxBase;

#define CYBRMATTR_DEPTH      0x80000007UL
#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define RECTFMT_RGB          0

static ULONG cyb_attr(struct BitMap *bm, ULONG attr)
{
    register ULONG _d0 __asm("d0") = attr;
    register struct BitMap *_a0 __asm("a0") = bm;
    register struct Library *_a6 __asm("a6") = CyberGfxBase;
    __asm volatile ("jsr %%a6@(-96:W)" : "+r"(_d0), "+r"(_a0) : "r"(_a6) : "d1", "a1", "cc", "memory");
    return _d0;
}

static void cyb_readrgb(UBYTE *dst, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w)
{
    register ULONG _d0 __asm("d0") = 0;
    register ULONG _d1 __asm("d1") = 0;
    register ULONG _d2 __asm("d2") = mod;
    register ULONG _d3 __asm("d3") = x;
    register ULONG _d4 __asm("d4") = y;
    register ULONG _d5 __asm("d5") = w;
    register ULONG _d6 __asm("d6") = 1;
    register ULONG _d7 __asm("d7") = RECTFMT_RGB;
    register UBYTE *_a0 __asm("a0") = dst;
    register struct RastPort *_a1 __asm("a1") = rp;
    register struct Library *_a6 __asm("a6") = CyberGfxBase;
    __asm volatile ("jsr %%a6@(-120:W)" : "+r"(_d0), "+r"(_d1), "+r"(_a0), "+r"(_a1)
                    : "r"(_d2), "r"(_d3), "r"(_d4), "r"(_d5), "r"(_d6), "r"(_d7), "r"(_a6) : "cc", "memory");
}

static BOOL is_rtg(struct BitMap *bm) { return CyberGfxBase && cyb_attr(bm, CYBRMATTR_ISCYBERGFX); }

static ULONG depth_of(struct BitMap *bm)
{
    if (is_rtg(bm)) return cyb_attr(bm, CYBRMATTR_DEPTH);
    return GFX39 ? GetBitMapAttr(bm, BMA_DEPTH) : bm->Depth;
}

static struct BitMap *bitmap_new(Snap *s, LONG w, LONG h, ULONG depth, struct BitMap *friend)
{
    struct BitMap *bm;
    ULONG i;
    if (GFX39) return AllocBitMap(w, h, depth, BMF_MINPLANES, friend);
    bm = (struct BitMap *)mem_alloc(sizeof(struct BitMap));
    if (!bm) return NULL;
    InitBitMap(bm, depth, w, h);
    s->own37 = TRUE;
    for (i = 0; i < depth; i++)
        if ((bm->Planes[i] = (PLANEPTR)AllocRaster(w, h)) == NULL) {
            while (i--) FreeRaster(bm->Planes[i], w, h);
            mem_free(bm);
            return NULL;
        }
    return bm;
}

/* Colours, mode and pixel shape.  Call in Forbid(). */
static void screen_info(Snap *s, struct Screen *scr)
{
    struct ViewPort *vp = &scr->ViewPort;
    struct DisplayInfo di;
    ULONG n = 1UL << (s->depth > 8 ? 8 : s->depth), i;
    s->modeid = GetVPModeID(vp);
    if (s->modeid == (ULONG)INVALID_ID) s->modeid = 0;
    s->xasp = 10; s->yasp = 11;
    if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof(di), DTAG_DISP, s->modeid) > 0 && di.Resolution.x && di.Resolution.y) {
        ULONG a = di.Resolution.x, b = di.Resolution.y;
        while (a > 255 || b > 255) { a >>= 1; b >>= 1; }
        s->xasp = (UWORD)(a ? a : 1); s->yasp = (UWORD)(b ? b : 1);
    }
    if (s->kind != SNAP_PLANAR) s->modeid = 0;   /* an RTG mode means nothing elsewhere */
    else if (s->modeid & HAM_KEY) n = s->depth > 6 ? 64 : 16;
    else if (s->modeid & EXTRAHALFBRITE_KEY) n = 32;
    if (vp->ColorMap && n > (ULONG)vp->ColorMap->Count) n = vp->ColorMap->Count;
    s->ncol = (UWORD)n;
    if (GFX39) {
        ULONG c[3];
        for (i = 0; i < n; i++) {
            GetRGB32(vp->ColorMap, i, 1, c);
            s->pal[i * 3] = (UBYTE)(c[0] >> 24); s->pal[i * 3 + 1] = (UBYTE)(c[1] >> 24); s->pal[i * 3 + 2] = (UBYTE)(c[2] >> 24);
        }
    } else for (i = 0; i < n; i++) {
        ULONG c = GetRGB4(vp->ColorMap, i);
        s->pal[i * 3] = (UBYTE)(((c >> 8) & 15) * 17); s->pal[i * 3 + 1] = (UBYTE)(((c >> 4) & 15) * 17); s->pal[i * 3 + 2] = (UBYTE)((c & 15) * 17);
    }
}

Snap *snap_take(struct Screen *scr, LONG x, LONG y, LONG w, LONG h, LONG *err)
{
    Snap *s = (Snap *)mem_alloc(sizeof(Snap));
    struct BitMap *src;
    ULONG sdepth;
    BOOL gone, rtg;
    *err = MSG_ERR_MEMORY;
    if (!s) return NULL;
    s->w = (WORD)w; s->h = (WORD)h;

    Forbid();
    gone = !screen_valid(scr);
    if (!gone) {
        src = scr->RastPort.BitMap;
        rtg = is_rtg(src);
        sdepth = depth_of(src);
        s->depth = (UBYTE)sdepth;
        s->bm = bitmap_new(s, w, h, sdepth, src);
        /* graphics may give a planar bitmap: useless for truecolour */
        if (s->bm && sdepth > 8 && !is_rtg(s->bm)) { FreeBitMap(s->bm); s->bm = NULL; }
        if (s->bm) {
            s->own = TRUE;
            BltBitMap(src, x, y, s->bm, 0, 0, w, h, 0xC0, 0xFF, NULL);
            WaitBlit();
        } else {                                 /* no room for a copy: read the screen itself */
            s->bm = src; s->ox = (WORD)x; s->oy = (WORD)y;
        }
        if (s->own ? is_rtg(s->bm) : rtg) s->kind = sdepth > 8 ? SNAP_TRUE : SNAP_CLUT;
        else if (sdepth > 8) s->kind = SNAP_TRUE;
        else s->kind = !GFX39 || (GetBitMapAttr(s->bm, BMA_FLAGS) & BMF_STANDARD) ? SNAP_PLANAR : SNAP_CLUT;
        screen_info(s, scr);
    }
    Permit();
    if (gone) { *err = 0; mem_free(s); return NULL; }

    if (s->kind == SNAP_TRUE && !CyberGfxBase) { *err = MSG_ERR_NOCYBER; snap_free(s); return NULL; }
    InitRastPort(&s->rp);
    s->rp.BitMap = s->bm;
    if (s->kind == SNAP_CLUT) {
        InitRastPort(&s->trp);
        s->tbm = AllocBitMap(((w + 15) & ~15) + 16, 1, 8, 0, NULL);
        s->trp.BitMap = s->tbm;
        s->line = (UBYTE *)mem_alloc((ULONG)((w + 15) & ~15) + 32);
        if (!s->tbm || !s->line) { snap_free(s); return NULL; }
    }
    *err = 0;
    return s;
}

void snap_free(Snap *s)
{
    LONG i;
    if (!s) return;
    WaitBlit();
    if (s->tbm) FreeBitMap(s->tbm);
    if (s->own) {
        if (s->own37) {
            for (i = 0; i < s->bm->Depth; i++) FreeRaster(s->bm->Planes[i], s->w, s->h);
            mem_free(s->bm);
        } else FreeBitMap(s->bm);
    }
    mem_free(s->line);
    mem_free(s);
}

void snap_row(Snap *s, LONG y, UBYTE *out)
{
    LONG x, p;
    y += s->oy;
    if (s->kind == SNAP_TRUE) { cyb_readrgb(out, (UWORD)(s->w * 3), &s->rp, s->ox, (UWORD)y, s->w); return; }
    if (s->kind == SNAP_CLUT) {
        ReadPixelLine8(&s->rp, s->ox, y, s->w, s->line, &s->trp);
        memcpy(out, s->line, s->w);
        return;
    }
    memset(out, 0, s->w);
    for (p = 0; p < s->bm->Depth; p++) {
        const UBYTE *b = s->bm->Planes[p];
        UBYTE bit = (UBYTE)(1 << p), m, v;
        UBYTE *o = out;
        if (!b) continue;
        if (b == (const UBYTE *)-1) { for (x = 0; x < s->w; x++) out[x] |= bit; continue; }
        b += y * s->bm->BytesPerRow + (s->ox >> 3);
        m = (UBYTE)(0x80 >> (s->ox & 7));
        for (x = s->w, v = *b++; x > 0; ) {
            if (!v && m == 0x80 && x >= 8) { o += 8; x -= 8; v = *b++; continue; }
            if (v & m) *o |= bit;
            o++; x--;
            if (!(m >>= 1)) { m = 0x80; v = *b++; }
        }
    }
}
