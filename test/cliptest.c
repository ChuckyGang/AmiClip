/*
 * cliptest.c - tests AmiClip from the outside, on the Amiga.
 *
 * Start AmiClip first, with test/AmiClip.prefs in ENV:.  This program opens
 * a window, draws text, drives the mouse and the keyboard through
 * input.device and compares what is in the clipboard.
 *
 *   cliptest STRESS W and cliptest STRESS R together: only the system's clipboard
 *   cliptest [DEPTH n]     n: 8, 15, 16, 24, 32 = an own RTG screen; else Workbench
 */
#include "amiclip.h"
#include <devices/clipboard.h>
#include <devices/input.h>
#include <libraries/iffparse.h>
#include <workbench/startup.h>
#include <proto/iffparse.h>
#include <proto/diskfont.h>
#include "../src/cliphandle.h"

struct ExecBase *SysBase; struct DosLibrary *DOSBase; struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase; struct Library *IFFParseBase, *DiskfontBase, *CyberGfxBase;
struct WBStartup *AmiClip_WBStartup;

static struct Screen *scr;
static struct Window *win;
static struct IOStdReq *io;
static LONG good, bad;
void tag(struct TagItem *t, ULONG id, ULONG data) { t->ti_Tag = id; t->ti_Data = data; }

static void say(const char *f, ...)
{
    static char b[2000]; va_list ap;
    va_start(ap, f); vsnprintf(b, sizeof(b), f, ap); va_end(ap);
    Write(Output(), b, strlen(b));
}

static void send(struct InputEvent *ie) { io->io_Command = IND_WRITEEVENT; io->io_Data = ie; io->io_Length = sizeof(*ie); DoIO((struct IORequest *)io); }
static void point(LONG x, LONG y)
{
    struct InputEvent ie; struct IEPointerPixel pp;
    memset(&ie, 0, sizeof(ie));
    pp.iepp_Screen = scr; pp.iepp_Position.X = x; pp.iepp_Position.Y = y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS; ie.ie_SubClass = IESUBCLASS_PIXEL; ie.ie_EventAddress = &pp;
    send(&ie); Delay(2);
}
static void event(UBYTE cl, UWORD code, UWORD q)
{
    struct InputEvent ie; memset(&ie, 0, sizeof(ie));
    ie.ie_Class = cl; ie.ie_Code = code; ie.ie_Qualifier = q; send(&ie); Delay(2);
}
static void drag_to(LONG x0, LONG y0, LONG x1, LONG y1, UWORD q)
{
    x0 += win->LeftEdge; x1 += win->LeftEdge; y0 += win->TopEdge; y1 += win->TopEdge;
    point(x0, y0); event(IECLASS_RAWMOUSE, IECODE_LBUTTON, q | IEQUALIFIER_LEFTBUTTON);
    point((x0 + x1) / 2, (y0 + y1) / 2); point(x1, y1); Delay(5);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, q);
}

static int strncmp_(const char *a, const char *b, LONG n) { while (n--) if (*a++ != *b++) return 1; return 0; }

static LONG clip(BOOL put, char *t, LONG max)
{
    struct IFFHandle *iff = AllocIFF(); LONG n = 0;
    iff->iff_Stream = (ULONG)ch_open(0); InitIFFasClip(iff);
    if (!OpenIFF(iff, put ? IFFF_WRITE : IFFF_READ)) {
        if (put) { PushChunk(iff, 0x46545854, ID_FORM, IFFSIZE_UNKNOWN); PushChunk(iff, 0, 0x43485253, IFFSIZE_UNKNOWN);
                   WriteChunkBytes(iff, t, strlen(t)); PopChunk(iff); PopChunk(iff); }
        else { StopChunk(iff, 0x46545854, 0x43485253); if (!ParseIFF(iff, IFFPARSE_SCAN)) n = ReadChunkBytes(iff, t, max - 1); if (n < 0) n = 0; t[n] = 0; while (!ParseIFF(iff, IFFPARSE_SCAN)) ; }
        CloseIFF(iff);
    }
    ch_close((struct ClipboardHandle *)iff->iff_Stream); FreeIFF(iff);
    return n;
}

static void check(const char *what, const char *want)
{
    static char got[1500]; struct DateStamp a, b; LONG ms = 0;
    DateStamp(&a);
    do { Delay(SysBase->LibNode.lib_Version < 39 ? 100 : 5); clip(FALSE, got, sizeof(got)); DateStamp(&b);
         ms = ((b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick) * 20; } while ((!strcmp(got, "-none-") || !got[0]) && ms < 40000);
    if (!strcmp(got, want)) { good++; say("ok    %s (%ld ms)\n", what, ms); }
    else { bad++; say("FAIL  %s (%ld ms)\n  want: [%s]\n  got:  [%s]\n", what, ms, want, got); }
}

static struct TextFont *font(const char *n, UWORD h)
{
    struct TextAttr ta; ta.ta_Name = (STRPTR)n; ta.ta_YSize = h; ta.ta_Style = 0; ta.ta_Flags = 0;
    return OpenDiskFont(&ta);
}
static LONG tx, ty, tw, th;
static void put(struct TextFont *f, ULONG style, LONG pen, LONG x, LONG y, const char *s)
{
    struct RastPort *rp = win->RPort;
    SetFont(rp, f); SetSoftStyle(rp, style, 0xff); SetAPen(rp, pen); SetDrMd(rp, JAM1);
    Move(rp, x, y + f->tf_Baseline); Text(rp, (STRPTR)s, strlen(s));
    tx = x; ty = y; tw = TextLength(rp, (STRPTR)s, strlen(s)); th = f->tf_YSize;
    SetSoftStyle(rp, 0, 0xff);
}
static void clear(LONG pen) { SetAPen(win->RPort, pen); RectFill(win->RPort, win->BorderLeft, win->BorderTop, win->Width - win->BorderRight - 1, win->Height - win->BorderBottom - 1); }

static void one(const char *name, UWORD h, ULONG style, LONG bg, LONG fg, const char *s)
{
    char d[80]; struct TextFont *f = font(name, h);
    AD_SNPRINTF(d, "%s %lu style %lu pen %lu on %lu", name, (ULONG)h, style, fg, bg);
    if (!f || f->tf_YSize != h) { say("skip  %s\n", d); if (f) CloseFont(f); return; }
    clear(bg); { static char cut[100]; LONG n = strlen(s); SetFont(win->RPort, f); while (TextLength(win->RPort, (STRPTR)s, n) > 540 || s[n - 1] == ' ') n--; strncpy(cut, s, n); cut[n] = 0; s = cut; }
    put(f, style, fg, 40, 30, s);
    clip(TRUE, "-none-", 0);
    drag_to(tx - 3, ty + th / 2, tx + tw + 3, ty + th / 2 + 2, IEQUALIFIER_CONTROL);
    check(d, s);
    CloseFont(f);
}

/* Many drags with much clipboard traffic at the same time.  mode D: copies
 * text; E: every drag is cancelled with Esc; F: nothing is dragged. */
static void storm(char mode)
{
    static char got[200]; struct TextFont *a = font("topaz.font", 8); LONG i, n, wrong = 0;
    clear(0); put(a, 0, 1, 40, 30, "Hello storm 123");
    for (i = 0; i < 120; i++) {
        clip(TRUE, "-none-", 0);
        if (mode == 'D' || mode == 'G') drag_to(37, 33, 200, 36, IEQUALIFIER_CONTROL);
        else if (mode == 'E') { point(win->LeftEdge + 30, win->TopEdge + 26); event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_CONTROL); point(win->LeftEdge + 200, win->TopEdge + 50);
                                event(IECLASS_RAWKEY, 0x45, IEQUALIFIER_CONTROL); event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0); }
        for (n = 0; n < (mode == 'D' ? 200 : mode == 'G' ? 60 : 8); n++) { Delay(2); clip(FALSE, got, sizeof(got)); if (strcmp(got, "-none-")) break; }
        if (strcmp(got, mode == 'D' ? "Hello storm 123" : "-none-")) wrong++;
        if (i % 20 == 19) say("%ld drags, %ld wrong [%s]\n", i + 1, wrong, got);
    }
    good = i - wrong; bad = wrong;
}

static UBYTE sbuf[100] = "in a string gadget", undo[100];
static struct StringInfo si = { sbuf, undo, 0, 100, 0, 0, 0, 0, 0, 0, NULL, 0, NULL };
static struct Gadget sg = { NULL, 40, 120, 120, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &si, 1, NULL };

static ULONG best_mode(ULONG depth)
{
    static struct TagItem t[4]; register ULONG d0 __asm("d0");
    register struct TagItem *a0 __asm("a0"); register struct Library *a6 __asm("a6");
    tag(&t[0], 0x80050000, depth); tag(&t[1], 0x80050001, 640); tag(&t[2], 0x80050002, 480); tag(&t[3], TAG_DONE, 0);
    a0 = t; a6 = CyberGfxBase;
    __asm volatile ("jsr %%a6@(-60:W)" : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    return d0;
}

static void suite(void)
{
    static const char pang[] = "Install the quick brown fox, 1024 times: \"jumps\" (over) [it]!";
    struct TextFont *a, *b; struct DateStamp d0, d1;
    LONG i;
    one("topaz.font", 8, 0, 0, 1, pang);
    one("topaz.font", 9, 0, 0, 1, pang);
    one("topaz.font", 8, 0, 1, 2, pang);
    one("topaz.font", 8, FSF_UNDERLINED, 0, 1, "Underlined Save as...");
    one("topaz.font", 8, FSF_BOLD, 0, 1, "Bold heading 123");
    one("topaz.font", 8, 0, 0, 1, "\xc5ngstr\xf6m \xe4r f\xe4rdigt");
    one("helvetica.font", 13, 0, 0, 1, pang);
    one("helvetica.font", 9, 0, 0, 1, pang);
    one("helvetica.font", 11, 0, 3, 1, pang);
    one("times.font", 15, 0, 0, 1, pang);
    one("times.font", 24, 0, 0, 1, "Times is large here");
    one("CGTimes.font", 40, 0, 0, 1, "Outline");
    one("ruby.font", 12, 0, 0, 1, pang);
    one("ruby.font", 15, 0, 0, 1, pang);
    one("diamond.font", 12, 0, 0, 1, pang);
    one("opal.font", 12, 0, 0, 1, pang);
    one("emerald.font", 20, 0, 0, 1, "Emerald twenty high");
    one("garnet.font", 16, 0, 0, 1, pang);
    one("courier.font", 13, 0, 0, 1, pang);

    one("topaz.font", 8, 0, 0, 1, "my_file__name: ____ -- <--->");
    a = font("topaz.font", 8); b = font("helvetica.font", 13); if (!b) b = a;
    /* several lines, indented, one empty; and a column */
    clear(0);
    put(a, 0, 1, 40, 30, "if (x == 1) {"); put(a, 0, 1, 72, 38, "return 10;"); put(a, 0, 1, 40, 46, "}"); put(a, 0, 1, 40, 62, "int y; /* z */");
    clip(TRUE, "-none-", 0); drag_to(30, 26, 400, 74, IEQUALIFIER_CONTROL);
    check("four lines with indent", "if (x == 1) {\n    return 10;\n}\n\nint y; /* z */");
    clip(TRUE, "-none-", 0); drag_to(40 + 7 * 8, 34, 40 + 10 * 8 - 2, 30, IEQUALIFIER_CONTROL);
    check("a part of a line", "= 1");
    /* nothing of the lines above and below, as in a Shell */
    clear(0); put(a, 0, 1, 40, 30, "3.SYS:> dir"); put(a, 0, 1, 40, 38, "AmiBackup-Scheduler"); put(a, 0, 1, 40, 46, "Hello from the console");
    clip(TRUE, "-none-", 0); drag_to(38, 41, 40 + 19 * 8, 42, IEQUALIFIER_CONTROL);
    check("one line of a Shell", "AmiBackup-Scheduler");
    clear(0); put(a, 0, 1, 72, 38, "return 10;");
    clip(TRUE, "-none-", 0); drag_to(40 + 9 * 8, 42, 40 + 9 * 8, 42, IEQUALIFIER_CONTROL);
    check("click on a word", "return"); Delay(25);           /* it is highlighted */
    if (b != a) {                                /* not the window's font, like an icon's name */
        clear(0); put(b, 0, 1, 40, 30, "one AmiBackup-Scheduler two"); SetFont(win->RPort, a);
        clip(TRUE, "-none-", 0); drag_to(tx + tw / 2, 30 + b->tf_Baseline - 2, tx + tw / 2, 30 + b->tf_Baseline - 2, IEQUALIFIER_CONTROL);
        check("click on a word in another font", "AmiBackup-Scheduler"); Delay(25);           /* it is highlighted */
    }

    /* two fonts, two colours, in a box like a gadget has */
    clear(0);
    SetAPen(win->RPort, 1); Move(win->RPort, 30, 26); Draw(win->RPort, 300, 26); Draw(win->RPort, 300, 44); Draw(win->RPort, 30, 44); Draw(win->RPort, 30, 26);
    put(b, 0, 1, 40, 29, "Volume Workbench"); put(a, 0, 2, tx + tw + 8, 29 + b->tf_Baseline - a->tf_Baseline, "is 42% full");
    clip(TRUE, "-none-", 0); drag_to(26, 24, 306, 47, IEQUALIFIER_CONTROL);
    check("two fonts and a box", a == b ? "Volume Workbench is 42% full" : "Volume Workbench is 42% full");

    /* nothing there: the clipboard must stay */
    clear(0); clip(TRUE, "keep me", 0); drag_to(30, 26, 300, 60, IEQUALIFIER_CONTROL); Delay(SysBase->AttnFlags ? 400 : 1500);
    check("no text leaves the clipboard alone", "keep me");
    /* Esc cancels */
    put(a, 0, 1, 40, 30, "cancel this");
    point(win->LeftEdge + 30, win->TopEdge + 26); event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_CONTROL); point(win->LeftEdge + 200, win->TopEdge + 50);
    event(IECLASS_RAWKEY, 0x45, IEQUALIFIER_CONTROL); event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0); Delay(40);
    check("Esc cancels", "keep me");

    /* the string gadget: copy it all, then paste into it */
    clear(0);
    AddGadget(win, &sg, -1); RefreshGList(&sg, win, NULL, 1);
    clip(TRUE, "-none-", 0); drag_to(60, 124, 60, 124, IEQUALIFIER_CONTROL);
    check("click on a string gadget", "in a string gadget");
    { static char p[] = "P\xe5sted: ~/#?@\\{}\"' 100%";
      clip(TRUE, p, 0); sbuf[0] = 0; si.BufferPos = si.DispPos = 0; RefreshGList(&sg, win, NULL, 1);
      ActivateGadget(&sg, win, NULL); Delay(10);
      event(IECLASS_RAWKEY, 0x34, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); event(IECLASS_RAWKEY, 0x34 | 0x80, 0); Delay(100);
      if (!strcmp((char *)sbuf, p)) { good++; say("ok    paste\n"); } else { bad++; say("FAIL  paste: [%s]\n", sbuf); }
      sbuf[0] = 0; si.BufferPos = si.DispPos = 0; RefreshGList(&sg, win, NULL, 1); ActivateGadget(&sg, win, NULL); Delay(10);
      event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_CONTROL | IEQUALIFIER_RBUTTON); event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_CONTROL); Delay(100);
      if (!strcmp((char *)sbuf, p)) { good++; say("ok    paste with the mouse\n"); } else { bad++; say("FAIL  paste with the mouse: [%s]\n", sbuf); }
      event(IECLASS_RAWKEY, 0x44, 0); Delay(5); }
    RemoveGadget(win, &sg);

    /* a full window, for the time it takes */
    clear(0);
    for (i = 0; i < 14; i++) put(a, 0, 1, 20, 14 + i * 9, "0123456789 The five boxing wizards jump quickly. ABCDEFG");
    clip(TRUE, "-none-", 0); DateStamp(&d0); drag_to(12, 12, 590, 14 + 14 * 9, IEQUALIFIER_CONTROL);
    { static char got[1500]; LONG n = 0; do { Delay(SysBase->LibNode.lib_Version < 39 ? 100 : 2); n = clip(FALSE, got, 1500); } while (!strcmp(got, "-none-")); DateStamp(&d1);
      say("%s  full window: %ld characters, %ld ms\n", n == 14 * 56 + 13 ? "ok  " : "FAIL", n, ((d1.ds_Minute - d0.ds_Minute) * 3000 + d1.ds_Tick - d0.ds_Tick) * 20);
      if (n == 14 * 56 + 13) good++; else { bad++; say("[%s]\n", got); } }

    /* pictures: compared on the PC */
    for (i = 0; i < 8; i++) { SetAPen(win->RPort, i); RectFill(win->RPort, 300 + i * 20, 60, 319 + i * 20, 90); }
    drag_to(13, 13, 500, 101, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); Delay(150);
    drag_to(100, 60, 100, 60, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); Delay(200);
    event(IECLASS_RAWKEY, 0x21, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); event(IECLASS_RAWKEY, 0xa1, 0); Delay(400);   /* the screen */
}

int main(void)
{
    struct MsgPort *mp; struct TagItem t[14]; LONG arg[2] = { 0, 0 }; struct RDArgs *rd; ULONG depth = 0; LONG n = 0;
    SysBase = *((struct ExecBase **)4UL);
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    IFFParseBase = OpenLibrary("iffparse.library", 37); DiskfontBase = OpenLibrary("diskfont.library", 36);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if ((rd = ReadArgs((STRPTR)"DEPTH/N,STRESS/K", arg, NULL)) != NULL) { if (arg[0]) depth = *(ULONG *)arg[0]; }
    if (arg[1] && *(char *)arg[1] == 'X') {       /* the same traffic as storm D, no AmiClip: with W in the other Shell */
        static char b[200]; LONG i, n;
        for (i = 0; i < 1500; i++) { clip(TRUE, "-none-", 0); for (n = 0; n < 4; n++) { Delay(2); clip(FALSE, b, sizeof(b)); } if (i % 300 == 299) say("X %ld\n", i + 1); }
        return 0;
    }
    if (arg[1] && (*(char *)arg[1] == 'W' || *(char *)arg[1] == 'R')) {                                /* two of these at once, without AmiClip: is the system's clipboard safe? */
        static char b[1500]; LONG i;
        for (i = 0; i < 1500; i++) { if (*(char *)arg[1] == 'W') { clip(TRUE, "some text for the clipboard", 0); Delay(3); } else { clip(FALSE, b, sizeof(b)); Delay(1); } }
        say("stress %s: %ld times, no crash\n", (char *)arg[1], i);
        return 0;
    }
    mp = CreateMsgPort(); io = (struct IOStdReq *)CreateIORequest(mp, sizeof(*io));
    OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0);
    if (depth) {
        ULONG id;
        if (!CyberGfxBase) { say("FAIL  no cybergraphics.library\n"); return 20; }
        id = best_mode(depth);
        say("== depth %lu, mode %lx\n", depth, id);
        tag(&t[0], SA_DisplayID, id); tag(&t[1], SA_Depth, depth); tag(&t[2], SA_Title, (ULONG)"cliptest"); tag(&t[3], SA_Width, 640); tag(&t[4], SA_Height, 480); tag(&t[5], TAG_DONE, 0);
        scr = OpenScreenTagList(NULL, t);
    } else { scr = LockPubScreen(NULL); say("== Workbench, %ldx%ld, depth %lu, exec %lu, cpu flags %lx\n", (LONG)scr->Width, (LONG)scr->Height,
                 GFX39 ? GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH) : (ULONG)scr->RastPort.BitMap->Depth, (ULONG)SysBase->LibNode.lib_Version, (ULONG)SysBase->AttnFlags); }
    if (!scr) { say("FAIL  no screen\n"); return 20; }
    tag(&t[n++], WA_CustomScreen, (ULONG)scr); tag(&t[n++], WA_Left, 10); tag(&t[n++], WA_Top, 20);
    tag(&t[n++], WA_Width, 610); tag(&t[n++], WA_Height, 150); tag(&t[n++], WA_Title, (ULONG)"cliptest");
    tag(&t[n++], WA_Activate, TRUE); tag(&t[n++], WA_DragBar, TRUE); tag(&t[n++], WA_DepthGadget, TRUE); tag(&t[n++], TAG_DONE, 0);
    win = OpenWindowTagList(NULL, t);
    if (!win) { say("FAIL  no window\n"); return 20; }
    Delay(50);
    { struct DateStamp a, b; volatile ULONG i; DateStamp(&a); for (i = 0; i < 100000; i++) ; DateStamp(&b);
      /* a 7 MHz 68000 needs about 1000 ms for this */
      say("speed: %ld ms\n", ((b.ds_Minute - a.ds_Minute) * 3000 + b.ds_Tick - a.ds_Tick) * 20); }
    if (arg[1] && *(char *)arg[1] == 'A') {      /* with ASK=1 in the settings: the file requester */
        LONG i;
        for (i = 0; i < 2; i++) {                /* Return takes the name; the second time the pointer closes it */
            struct Window *w, *mine = win;
            drag_to(100, 60, 200, 80, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); Delay(250);
            for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "Save picture", 12)) break;
            if (!w) { say("FAIL  no requester\n"); bad++; break; }
            if (!i) { event(IECLASS_RAWKEY, 0x44, 0); event(IECLASS_RAWKEY, 0xc4, 0); Delay(50);
                      for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "Save picture", 12)) { event(IECLASS_RAWKEY, 0x44, 0); event(IECLASS_RAWKEY, 0xc4, 0); break; } }
            else { win = w; { LONG x = w->LeftEdge + 8, y = w->TopEdge + 5; point(x, y); } event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0); event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0); win = mine; }
            Delay(150);
            for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "Save picture", 12)) break;
            if (w) { bad++; say("FAIL  requester %ld still open\n", i); } else { good++; say("ok    requester %ld\n", i); }
        }
    } else if (arg[1] && *(char *)arg[1] == 'Z') {      /* the buttons: Save, open again, Quit */
        LONG i;
        for (i = 0; i < 2; i++) {
            struct Window *w, *mine = win;
            if (!i) { event(IECLASS_RAWKEY, 0x33, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); event(IECLASS_RAWKEY, 0xb3, 0); }
            else Execute((STRPTR)"T9:prog/AmiClip", 0, Output());      /* started again: shows the window */
            Delay(150);
            for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "AmiClip", 7)) break;
            if (!w) { say("FAIL  no window %ld\n", i); bad++; break; }
            win = w; { LONG x = i ? w->Width - 40 : 40, y = w->Height - w->BorderBottom - 10; w = NULL;
              point(win->LeftEdge + x, win->TopEdge + y); event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0); event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0); }
            win = mine; Delay(100);
            for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "AmiClip", 7)) break;
            if (w) { say("FAIL  window %ld still there\n", i); bad++; } else { good++; say("ok    %s\n", i ? "Quit" : "Save"); }
        }
    } else if (arg[1] && *(char *)arg[1] == 'S') {      /* AmiClip photographs and reads its own window */
        struct Window *w; static char got[1500]; struct DateStamp d0, d1; LONG n = 0;
        event(IECLASS_RAWKEY, 0x33, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); event(IECLASS_RAWKEY, 0xb3, 0); Delay(150);
        for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->Title && !strncmp_((char *)w->Title, "AmiClip", 7)) break;
        if (!w) { say("FAIL  no settings window\n"); bad++; }
        else {
            struct Window *mine = win;
            win = w; drag_to(w->Width / 2, 4, w->Width / 2, 4, IEQUALIFIER_CONTROL | IEQUALIFIER_LSHIFT); Delay(500);
            clip(TRUE, "-none-", 0); DateStamp(&d0);
            drag_to(2, 12, w->Width - 3, w->Height - 3, IEQUALIFIER_CONTROL); win = mine;
            do { Delay(100); clip(FALSE, got, sizeof(got)); } while (!strcmp(got, "-none-") && ++n < 60);
            DateStamp(&d1);
            if (n < 60) good++; else bad++;
            say("%s  own window, %ld ms\n[%s]\n", n < 60 ? "ok  " : "FAIL", ((d1.ds_Minute - d0.ds_Minute) * 3000 + d1.ds_Tick - d0.ds_Tick) * 20, got);
        }
    } else if (arg[1]) storm(*(char *)arg[1]); else suite();
    say("== %ld ok, %ld failed\n", good, bad);
    CloseWindow(win); if (depth) CloseScreen(scr); else UnlockPubScreen(NULL, scr);
    CloseDevice((struct IORequest *)io); DeleteIORequest(io); DeleteMsgPort(mp);
    if (rd) FreeArgs(rd);
    return bad ? 10 : 0;
}
