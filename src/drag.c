/* drag.c - the frame that follows the mouse, and what happens at the end. */
#include "amiclip.h"
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/sghooks.h>
#include <proto/layers.h>

struct Library *LayersBase;

static BOOL shown;                               /* the frame is on the screen */
static WORD fx0, fy0, fx1, fy1;
static BOOL flash;                               /* show what was read: fx0.. */

#define CLICK 3                                  /* a drag shorter than this is a click */

BOOL screen_valid(struct Screen *s)
{
    struct Screen *p;
    for (p = IntuitionBase->FirstScreen; p; p = p->NextScreen) if (p == s) return TRUE;
    return FALSE;
}

static LONG clamp(LONG v, LONG max) { return v < 0 ? 0 : v >= max ? max - 1 : v; }

/* Inverts the frame: once draws it, twice removes it.  No layer is locked:
 * holding layer locks during a drag can block input.device, and then the
 * mouse button would never come up. */
static void frame(struct Screen *s)
{
    struct RastPort rp;
    Forbid();
    if (screen_valid(s)) {
        InitRastPort(&rp);
        rp.BitMap = s->RastPort.BitMap;
        SetDrMd(&rp, COMPLEMENT);
        RectFill(&rp, fx0, fy0, fx1, fy0);
        if (fy1 > fy0) RectFill(&rp, fx0, fy1, fx1, fy1);
        if (fy1 > fy0 + 1) {
            RectFill(&rp, fx0, fy0 + 1, fx0, fy1 - 1);
            if (fx1 > fx0) RectFill(&rp, fx1, fy0 + 1, fx1, fy1 - 1);
        }
        WaitBlit();
    }
    Permit();
}

/* Inverts what was read, for a moment.  With the layers locked nobody draws
 * there meanwhile, so nothing of it stays behind.  Only for after a drag. */
static void highlight(struct Screen *s)
{
    struct RastPort rp;
    BOOL ok;
    Forbid();
    ok = screen_valid(s);
    if (ok) {
        LockLayers(&s->LayerInfo);               /* may wait, and then others run */
        ok = screen_valid(s);
    }
    if (ok) {
        InitRastPort(&rp);
        rp.BitMap = s->RastPort.BitMap;
        SetDrMd(&rp, COMPLEMENT);
        RectFill(&rp, fx0, fy0, fx1, fy1);
        WaitBlit();
        Delay(10);
        if (screen_valid(s)) {
            RectFill(&rp, fx0, fy0, fx1, fy1);
            WaitBlit();
            UnlockLayers(&s->LayerInfo);
        }
    }
    Permit();
}

static void frame_off(struct Screen *s) { if (shown) { frame(s); shown = FALSE; } }

/* ---- what is under the pointer ----------------------------------------- */
typedef struct {
    struct Window *win;
    WORD x, y, w, h;                             /* the window, on the screen */
    struct TextFont *font[MAXFONTS];
    LONG nfonts;
} Under;

static void add_font(Under *u, struct TextFont *f)
{
    LONG i;
    if (!f || u->nfonts >= MAXFONTS || f->tf_YSize < 5 || f->tf_YSize > 64 || !f->tf_CharData || !f->tf_CharLoc) return;
    if (f->tf_Style & FSF_COLORFONT) return;
    for (i = 0; i < u->nfonts; i++)
        if (u->font[i] == f || (u->font[i]->tf_CharData == f->tf_CharData && u->font[i]->tf_YSize == f->tf_YSize)) return;
    f->tf_Accessors++;                           /* it stays while we look at it */
    u->font[u->nfonts++] = f;
}

static void under_free(Under *u)
{
    LONG i;
    for (i = 0; i < u->nfonts; i++) CloseFont(u->font[i]);
    u->nfonts = 0;
}

/* The window at this place, and the fonts to look for: first the window's,
 * then the screen's, then all others in memory. */
static BOOL under(Under *u, struct Screen *s, LONG x, LONG y)
{
    struct Layer *l;
    struct Window *w;
    struct Node *n;
    BOOL ok;
    memset(u, 0, sizeof(*u));
    Forbid();
    ok = screen_valid(s);
    if (ok) {
        LockLayerInfo(&s->LayerInfo);
        l = WhichLayer(&s->LayerInfo, x, y);
        w = l ? (struct Window *)l->Window : NULL;
        UnlockLayerInfo(&s->LayerInfo);
        if (w) {                                 /* is it still there? */
            struct Window *p;
            for (p = s->FirstWindow; p && p != w; p = p->NextWindow) ;
            w = p;
        }
        if (w) {
            u->win = w;
            u->x = w->LeftEdge; u->y = w->TopEdge; u->w = w->Width; u->h = w->Height;
            if (w->RPort) add_font(u, w->RPort->Font);
            add_font(u, w->IFont);
        }
        add_font(u, s->RastPort.Font);
        add_font(u, GfxBase->DefaultFont);
        for (n = GfxBase->TextFonts.lh_Head; n->ln_Succ; n = n->ln_Succ)
            add_font(u, (struct TextFont *)n);
    }
    Permit();
    return ok;
}

/* ---- the contents of a string gadget ------------------------------------ */
static const char *gadget_text(struct Gadget *g, LONG x, LONG y, LONG w, LONG h)
{
    for (; g; g = g->NextGadget) {
        LONG gx = g->LeftEdge, gy = g->TopEdge, gw = g->Width, gh = g->Height;
        if (g->Flags & GFLG_RELRIGHT)  gx += w - 1;
        if (g->Flags & GFLG_RELBOTTOM) gy += h - 1;
        if (g->Flags & GFLG_RELWIDTH)  gw += w;
        if (g->Flags & GFLG_RELHEIGHT) gh += h;
        if (x < gx || y < gy || x >= gx + gw || y >= gy + gh) continue;
        if ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET && g->SpecialInfo)
            return (const char *)((struct StringInfo *)g->SpecialInfo)->Buffer;
        if ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET) {
            Class *c = OCLASS(g);
            for (; c; c = c->cl_Super)
                if (c->cl_ID && !strcmp((const char *)c->cl_ID, "strgclass")) {
                    ULONG v = 0;
                    return GetAttr(STRINGA_TextVal, g, &v) ? (const char *)v : NULL;
                }
        }
    }
    return NULL;
}

static char *string_under(struct Window *win, struct Screen *s, LONG x, LONG y)
{
    struct Window *p;
    const char *t = NULL;
    char *r = NULL;
    Forbid();
    if (win && screen_valid(s)) {
        for (p = s->FirstWindow; p && p != win; p = p->NextWindow) ;
        if (p) {
            x -= p->LeftEdge; y -= p->TopEdge;
            if (p->FirstRequest && p->FirstRequest->ReqGadget)
                t = gadget_text(p->FirstRequest->ReqGadget,
                                x - p->FirstRequest->LeftEdge - p->BorderLeft,
                                y - p->FirstRequest->TopEdge - p->BorderTop,
                                p->FirstRequest->Width, p->FirstRequest->Height);
            else t = gadget_text(p->FirstGadget, x, y, p->Width, p->Height);
            if (t && *t && (r = (char *)mem_alloc(strlen(t) + 1)) != NULL) strcpy(r, t);
        }
    }
    Permit();
    return r;
}

/* ---- text ---------------------------------------------------------------- */
typedef struct { ULONG rgb, n; } Count;
#define HASH 2048

static ULONG slot_of(Count *t, ULONG rgb)
{
    ULONG i = (rgb ^ (rgb >> 7) ^ (rgb >> 14)) & (HASH - 1), k;
    for (k = 0; k < 64; k++, i = (i + 1) & (HASH - 1))
        if (!t[i].n || t[i].rgb == rgb) return i;
    return HASH;                                 /* crowded: a photo, not text */
}

/* The snapshot as one byte a pixel, and the colours that text may have. */
static BOOL image_fill(Image *im, Snap *s)
{
    ULONG *cnt = (ULONG *)mem_alloc(256 * sizeof(ULONG));
    ULONG total = (ULONG)im->w * im->h, x, y, i, k;
    BOOL ok = cnt != NULL;
    if (ok && s->kind != SNAP_TRUE) {
        for (y = 0; y < (ULONG)im->h; y++) {
            UBYTE *p = im->pix + y * im->w;
            snap_row(s, (LONG)y, p);
            for (x = 0; x < (ULONG)im->w; x++) cnt[p[x]]++;
        }
    } else if (ok) {
        Count *t = (Count *)mem_alloc(HASH * sizeof(Count));
        UBYTE *row = (UBYTE *)mem_alloc((ULONG)im->w * 3 + 16);
        ok = t && row;
        if (ok) {
            ULONG last = ~0UL, slot = HASH;
            UBYTE num = 255;
            for (y = 0; y < (ULONG)im->h; y++) {
                UBYTE *p = row;
                snap_row(s, (LONG)y, row);
                for (x = 0; x < (ULONG)im->w; x++, p += 3) {
                    ULONG c = ((ULONG)p[0] << 16) | ((ULONG)p[1] << 8) | p[2];
                    if (c != last) { last = c; slot = slot_of(t, c); }       /* mostly runs */
                    if (slot < HASH) { t[slot].rgb = c; t[slot].n++; }
                }
            }
            /* the 255 most frequent get a number, 255 is "any other" */
            for (k = 0; k < 255; k++) {
                ULONG best = HASH;
                for (i = 0; i < HASH; i++)
                    if (t[i].n && !(t[i].rgb >> 24) && (best == HASH || t[i].n > t[best].n)) best = i;
                if (best == HASH) break;
                cnt[k] = t[best].n;
                t[best].rgb |= (k + 1) << 24;
            }
            last = ~0UL;
            for (y = 0; y < (ULONG)im->h; y++) {
                UBYTE *p = row, *q = im->pix + y * im->w;
                snap_row(s, (LONG)y, row);
                for (x = 0; x < (ULONG)im->w; x++, p += 3) {
                    ULONG c = ((ULONG)p[0] << 16) | ((ULONG)p[1] << 8) | p[2];
                    if (c == last) { q[x] = num; continue; }
                    last = c;
                    i = (c ^ (c >> 7) ^ (c >> 14)) & (HASH - 1);
                    for (k = 0; k < 64 && t[i].n && (t[i].rgb & 0xffffff) != c; k++) i = (i + 1) & (HASH - 1);
                    q[x] = num = (k < 64 && t[i].n && (t[i].rgb >> 24)) ? (UBYTE)((t[i].rgb >> 24) - 1) : 255;
                }
            }
            cnt[255] = 0;
        }
        mem_free(t);
        mem_free(row);
    }
    if (ok) for (im->ninks = 0; im->ninks < 12; ) {
        ULONG best = 0;
        for (i = 1; i < 256; i++) if (cnt[i] > cnt[best]) best = i;
        if (cnt[best] < 3) break;
        if (cnt[best] < total / 10 * 7) im->ink[im->ninks++] = (UBYTE)best;       /* else the background */
        cnt[best] = 0;
    }
    mem_free(cnt);
    return ok;
}

#ifdef DEBUG
void timeit(const char *what)
{
    static struct DateStamp o; struct DateStamp n; char b[80]; BPTR f;
    DateStamp(&n);
    AD_SNPRINTF(b, "%s %ld\n", what, ((n.ds_Minute - o.ds_Minute) * 3000 + n.ds_Tick - o.ds_Tick) * 20);
    if ((f = Open((STRPTR)"T9:time", MODE_READWRITE)) != 0) { Seek(f, 0, OFFSET_END); Write(f, b, strlen(b)); Close(f); }
    DateStamp(&o);
}
#endif

static void copied(const char *t, ULONG len)
{
    char b[120], first[40];
    ULONG i;
    if (!clip_put(t, len)) { gui_status(GS(MSG_ST_CLIPFAIL)); DisplayBeep(NULL); return; }
    for (i = 0; i < sizeof(first) - 1 && i < len && t[i] != '\n'; i++) first[i] = t[i];
    first[i] = 0;
    AD_SNPRINTF(b, GS(MSG_ST_COPIED), len, first);
    gui_status(b);
}

static void do_text(struct Screen *s, LONG x0, LONG y0, LONG x1, LONG y1, BOOL click)
{
    Under u;
    Image im;
    Snap *sn;
    LONG err = 0, mx = 64, my = 0, i, gx0, gy0, gx1, gy1;
    ULONG len = 0;
    char *t = NULL;
    WORD sw = s->Width, sh = s->Height;

    if (!under(&u, s, x0, y0)) return;
    if (click && (t = string_under(u.win, s, x0, y0)) != NULL) {
        copied(t, strlen(t));
        mem_free(t);
        under_free(&u);
        return;
    }
    /* Look a little further than the frame, to see whole characters. */
    for (i = 0; i < u.nfonts; i++) if (u.font[i]->tf_YSize > my) my = u.font[i]->tf_YSize;
    if (click) mx = 500;
    gx0 = clamp(x0 - mx, sw); gx1 = clamp(x1 + mx, sw);
    gy0 = clamp(y0 - my, sh); gy1 = clamp(y1 + my, sh);
    memset(&im, 0, sizeof(im));
    sn = snap_take(s, gx0, gy0, gx1 - gx0 + 1, gy1 - gy0 + 1, &err);
    if (sn) {
#ifdef DEBUG
        { static ULONG n; char b[40]; AD_SNPRINTF(b, "T9:snap%02lu.iff", n++); ilbm_save(sn, b); }
#endif
        TIMEIT("start");
        im.w = sn->w; im.h = sn->h;
        im.rx0 = (WORD)(x0 - gx0); im.rx1 = (WORD)(x1 - gx0);
        im.ry0 = (WORD)(y0 - gy0); im.ry1 = (WORD)(y1 - gy0);
        im.word = click;
        im.pix = (UBYTE *)mem_alloc((ULONG)im.w * im.h + 32);
        if (im.pix && image_fill(&im, sn)) { TIMEIT("  fill"); t = recog(&im, u.font, u.nfonts, &len, &err); }
        else err = MSG_ERR_MEMORY;
        mem_free(im.pix);
        snap_free(sn);
        TIMEIT("  end");
    }
    under_free(&u);
    if (t && len) {
        copied(t, len);
        fx0 = (WORD)clamp(gx0 + im.wx0, sw); fx1 = (WORD)clamp(gx0 + im.wx1, sw);
        fy0 = (WORD)clamp(gy0 + im.wy0, sh);     fy1 = (WORD)clamp(gy0 + im.wy1, sh);
        flash = TRUE;
    } else {
        gui_status(GS(err ? err : MSG_ST_NOTEXT));
        DisplayBeep(NULL);
    }
    mem_free(t);
}

/* ---- picture ------------------------------------------------------------- */
static BOOL exists(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l) UnLock(l);
    return l != 0;
}

static void do_picture(struct Screen *s, LONG x0, LONG y0, LONG x1, LONG y1, BOOL click)
{
    static UWORD number = 1;
    char path[340], b[420];
    Snap *sn;
    LONG err = 0;
    if (click) {                                 /* the whole window, or the screen */
        Under u;
        if (!under(&u, s, x0, y0)) return;
        if (u.win) { x0 = u.x; y0 = u.y; x1 = u.x + u.w - 1; y1 = u.y + u.h - 1; }
        else       { x0 = y0 = 0; x1 = s->Width - 1; y1 = s->Height - 1; }
        under_free(&u);
        x0 = clamp(x0, s->Width); x1 = clamp(x1, s->Width);
        y0 = clamp(y0, s->Height); y1 = clamp(y1, s->Height);
    }
    sn = snap_take(s, x0, y0, x1 - x0 + 1, y1 - y0 + 1, &err);
    if (!sn) { if (err) gui_error(GS(err)); return; }
    for (;;) {
        char name[24];
        AD_SNPRINTF(name, "AmiClip-%03lu.iff", (ULONG)number);
        str_copy(path, prefs.drawer, sizeof(path) - 32);
        AddPart((STRPTR)path, (STRPTR)name, sizeof(path));
        if (number == 9999 || !exists(path)) break;
        number++;
    }
    if (!prefs.ask || gui_ask_file(path, sizeof(path))) {
        if (ilbm_save(sn, path)) {
            AD_SNPRINTF(b, GS(MSG_ST_SAVED), path);
            gui_status(b);
        } else {
            char why[84];
            LONG e = IoErr();
            why[0] = 0;
            Fault(e, NULL, (STRPTR)why, sizeof(why));
            AD_SNPRINTF(b, GS(MSG_ERR_SAVE), path, why);
            gui_error(b);
        }
    }
    snap_free(sn);
}

void screenshot(void)
{
    struct Screen *s;
    LONG w = 0, h = 0;
    Forbid();
    if (drag.state != ST_IDLE) s = NULL;         /* the frame would be in the picture */
    else {
        drag.busy = TRUE;
        s = IntuitionBase->FirstScreen;
        if (s) { w = s->Width; h = s->Height; }
    }
    Permit();
    if (s) do_picture(s, 0, 0, w - 1, h - 1, FALSE);
    if (drag.state == ST_IDLE) drag.busy = FALSE;
}

/* ---- called when input.c has news ---------------------------------------- */
void drag_signal(void)
{
    struct Screen *s = drag.scr;
    UBYTE st = drag.state;
    WORD x, y, x0, y0, x1, y1;
    if (st == ST_EAT || st == ST_IDLE) { frame_off(s); return; }
    if (st == ST_DRAG) {
        Forbid();
        if (screen_valid(s)) { x = (WORD)clamp(s->MouseX, s->Width); y = (WORD)clamp(s->MouseY, s->Height); }
        else { x = drag.sx; y = drag.sy; drag.state = ST_EAT; }
        Permit();
    } else { x = drag.ex; y = drag.ey; }
    x0 = drag.sx < x ? drag.sx : x; x1 = drag.sx < x ? x : drag.sx;
    y0 = drag.sy < y ? drag.sy : y; y1 = drag.sy < y ? y : drag.sy;
    if (st == ST_DRAG) {
        if (shown && x0 == fx0 && x1 == fx1 && y0 == fy0 && y1 == fy1) return;
        frame_off(s);
        if (x1 - x0 < CLICK && y1 - y0 < CLICK) return;
        fx0 = x0; fx1 = x1; fy0 = y0; fy1 = y1;
        frame(s);
        shown = TRUE;
        return;
    }
    /* the button is up */
    frame_off(s);
    drag.busy = TRUE;
    Forbid();
    if (!screen_valid(s)) s = NULL;
    else {
        x0 = (WORD)clamp(x0, s->Width);  x1 = (WORD)clamp(x1, s->Width);
        y0 = (WORD)clamp(y0, s->Height); y1 = (WORD)clamp(y1, s->Height);
    }
    Permit();
    if (s) {
        BOOL click = x1 - x0 < CLICK && y1 - y0 < CLICK;
        if (drag.mode == MODE_TEXT) do_text(s, x0, y0, x1, y1, click);
        else do_picture(s, x0, y0, x1, y1, click);
    }
    drag.state = ST_IDLE;
    drag.busy = FALSE;
    if (flash) {                                 /* a new drag may start meanwhile */
        flash = FALSE;
        highlight(s);
    }
}
