/* amiclip.h - what the parts of AmiClip share. */
#ifndef AMICLIP_H
#define AMICLIP_H

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include "clib.h"
#include "locale_support.h"
#include "version.h"

unsigned long strlen(const char *s);

extern struct ExecBase      *SysBase;
extern struct DosLibrary    *DOSBase;
extern struct IntuitionBase *IntuitionBase;
extern struct GfxBase       *GfxBase;
extern struct Library       *GadToolsBase;
extern struct Library       *CxBase;
extern struct Library       *IFFParseBase;
extern struct Library       *KeymapBase;
extern struct Library       *CyberGfxBase;       /* NULL: no RTG system */

#define GFX39 (GfxBase->LibNode.lib_Version >= 39)

void *mem_alloc(ULONG size);                     /* cleared */
void  mem_free(void *p);
void  str_copy(char *dst, const char *src, ULONG size);
void  tag(struct TagItem *t, ULONG id, ULONG data);

/* ---- prefs.c ---------------------------------------------------------- */
#define Q_CTRL   1
#define Q_SHIFT  2
#define Q_ALT    4
#define Q_LAMIGA 8
#define Q_RAMIGA 16
#define Q_COUNT  5

enum { BUT_LEFT, BUT_MIDDLE, BUT_RIGHT, BUT_OFF };            /* off: only for paste */
enum { MODE_TEXT, MODE_PICTURE, MODE_PASTE, MODE_COUNT };    /* paste: a click, no drag */

typedef struct {
    UBYTE qual[MODE_COUNT];                      /* Q_... */
    UBYTE button[MODE_COUNT];                    /* BUT_... */
    char  pastekey[64], popkey[64], shotkey[64]; /* commodities descriptions */
    UBYTE speed;                                 /* 0 fast, 1 normal, 2 slow */
    UBYTE ask;                                   /* ask for a file name */
    char  drawer[256];
} Prefs;

extern Prefs prefs;
void prefs_load(void);
BOOL prefs_save(const Prefs *p, BOOL permanent);

/* ---- input.c: runs inside input.device --------------------------------- */
enum { ST_IDLE, ST_DRAG, ST_DONE, ST_EAT };

typedef struct {
    volatile UBYTE state, mode, busy, button;
    volatile UBYTE paste;                        /* the paste button was clicked */
    struct Screen *volatile scr;
    volatile WORD sx, sy, ex, ey;                /* on that screen */
    struct Task *task;
    ULONG sig;
} Drag;

extern Drag drag;
void input_action(void);                         /* the commodities custom function */

/* ---- drag.c ------------------------------------------------------------ */
void drag_signal(void);
void screenshot(void);                           /* the front screen, to a file */
BOOL screen_valid(struct Screen *s);             /* call in Forbid() */

/* ---- grab.c: a copy of a part of a screen ------------------------------- */
enum { SNAP_PLANAR, SNAP_CLUT, SNAP_TRUE };

typedef struct {
    struct BitMap  *bm;
    WORD   ox, oy, w, h;                         /* of the part, inside bm */
    UBYTE  kind, depth, own, own37;
    struct RastPort rp, trp;
    struct BitMap  *tbm;
    UBYTE  *line;
    /* what the picture file wants to know about the screen */
    ULONG  modeid;
    UWORD  ncol, xasp, yasp;
    UBYTE  pal[768];
} Snap;

Snap *snap_take(struct Screen *s, LONG x, LONG y, LONG w, LONG h, LONG *err);
void  snap_free(Snap *s);
void  snap_row(Snap *s, LONG y, UBYTE *out);     /* pens, or R,G,B when SNAP_TRUE */

/* ---- recog.c: pixels to text ------------------------------------------- */
#define MAXFONTS 32
typedef struct {
    UBYTE *pix;                                  /* w * h, a colour number each */
    WORD   w, h;
    UBYTE  ink[12];                              /* colours that may be text */
    WORD   ninks;
    WORD   rx0, ry0, rx1, ry1;                   /* the wanted part, inclusive */
    BOOL   word;                                 /* only the word at rx0, ry0 */
    WORD   wx0, wy0, wx1, wy1;                   /* filled in: where the text found is */
} Image;

char *recog(Image *im, struct TextFont **font, LONG nfonts, ULONG *len, LONG *err);

/* ---- ilbm.c ------------------------------------------------------------- */
BOOL ilbm_save(Snap *s, const char *path);       /* FALSE: IoErr() */

/* ---- clip.c ------------------------------------------------------------- */
BOOL clip_put(const char *text, ULONG len);
void paste_start(void);                          /* or stop, when it runs */
void paste_step(void);
extern BOOL pasting;

/* ---- gui.c -------------------------------------------------------------- */
BOOL  gui_open(void);
void  gui_close(void);
ULONG gui_mask(void);
void  gui_events(void);
void  gui_status(const char *s);
void  gui_error(const char *s);
BOOL  gui_ask_file(char *path, ULONG size);      /* asl, for a picture */
void  gui_ask_drawer(void);

#ifdef DEBUG
void timeit(const char *what);
#define TIMEIT(x) timeit(x)
#else
#define TIMEIT(x)
#endif

/* ---- main.c ------------------------------------------------------------- */
extern BOOL quit;
BOOL hotkeys_set(void);                          /* from prefs */
BOOL hotkey_ok(const char *s);

#endif
