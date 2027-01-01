/*
 * main.c - AmiClip: a commodity that copies text (and pictures) from any
 * window and types the clipboard into any program.
 */
#include "amiclip.h"
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <libraries/commodities.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/commodities.h>
#include <proto/icon.h>

/* "Version AmiClip" string, kept alive through a volatile read below. */
const char amiclip_ver[] = AMICLIP_VERSTRING;

struct ExecBase      *SysBase;
struct DosLibrary    *DOSBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase       *GfxBase;
struct Library       *GadToolsBase, *CxBase, *IconBase;
extern struct Library *LayersBase;

/* Set by _start on a Workbench launch (support/gcc8_c_support.c). */
struct WBStartup *AmiClip_WBStartup;

BOOL quit;

#define EVT_PASTE 1
#define EVT_POP   2
#define EVT_SHOT  3

static struct MsgPort *port;
static CxObj *broker, *hot[3];
static LONG  opt_pri;
static BOOL  opt_popup = TRUE;

/* ---- small helpers -------------------------------------------------------- */
void *mem_alloc(ULONG size) { return AllocVec(size ? size : 1, MEMF_ANY | MEMF_CLEAR); }
void  mem_free(void *p) { if (p) FreeVec(p); }
void  str_copy(char *dst, const char *src, ULONG size)
{
    while (size > 1 && *src) { *dst++ = *src++; size--; }
    if (size) *dst = 0;
}
void tag(struct TagItem *t, ULONG id, ULONG data) { t->ti_Tag = id; t->ti_Data = data; }

/* ---- hotkeys --------------------------------------------------------------- */
BOOL hotkey_ok(const char *s)
{
    IX ix;
    memset(&ix, 0, sizeof(ix));
    ix.ix_Version = IX_VERSION;
    return *s && ParseIX((STRPTR)s, &ix) == 0;
}

/* A key that repeats, Caps Lock or a mouse button must not let the hotkey
 * through to the program: a console shows Ctrl V as an inverted V. */
#define ANY_QUAL (IEQUALIFIER_REPEAT | IEQUALIFIER_CAPSLOCK | IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON | IEQUALIFIER_MIDBUTTON)

static CxObj *hotkey(const char *descr, ULONG id)
{
    CxObj *f = CxFilter((STRPTR)descr);
    IX ix;
    if (!f) return NULL;
    memset(&ix, 0, sizeof(ix));
    ix.ix_Version = IX_VERSION;
    if (!ParseIX((STRPTR)descr, &ix)) {
        ix.ix_QualMask &= (UWORD)~(ANY_QUAL & ~ix.ix_Qualifier);      /* unless it is asked for */
        SetFilterIX(f, &ix);
    }
    AttachCxObj(f, CxSender(port, id));
    AttachCxObj(f, CxTranslate(NULL));
    if (CxObjError(f)) { DeleteCxObjAll(f); return NULL; }
    return f;
}

BOOL hotkeys_set(void)
{
    LONG i;
    BOOL ok = TRUE;
    for (i = 0; i < 3; i++) if (hot[i]) { DeleteCxObjAll(hot[i]); hot[i] = NULL; }
    if (prefs.pastekey[0]) { if ((hot[0] = hotkey(prefs.pastekey, EVT_PASTE)) != NULL) AttachCxObj(broker, hot[0]); else ok = FALSE; }
    if (prefs.popkey[0])   { if ((hot[1] = hotkey(prefs.popkey, EVT_POP)) != NULL)     AttachCxObj(broker, hot[1]); else ok = FALSE; }
    if (prefs.shotkey[0])  { if ((hot[2] = hotkey(prefs.shotkey, EVT_SHOT)) != NULL)   AttachCxObj(broker, hot[2]); else ok = FALSE; }
    return ok;
}

/* ---- arguments: Shell or tooltypes ------------------------------------------ */
static BOOL is_no(const char *s) { return s && (s[0] == 'n' || s[0] == 'N'); }

static void options(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    if (me->pr_CLI) {
        LONG a[2] = { 0, 0 };
        struct RDArgs *rd = ReadArgs((STRPTR)"CX_PRIORITY/N/K,CX_POPUP/K", a, NULL);
        if (rd) {
            if (a[0]) opt_pri = *(LONG *)a[0];
            if (a[1]) opt_popup = !is_no((const char *)a[1]);
            FreeArgs(rd);
        } else { PrintFault(IoErr(), (STRPTR)"AmiClip"); quit = TRUE; }
    } else if (AmiClip_WBStartup && AmiClip_WBStartup->sm_NumArgs > 0 && IconBase) {
        struct WBArg *wa = AmiClip_WBStartup->sm_ArgList;
        BPTR old = CurrentDir(wa->wa_Lock);
        struct DiskObject *d = GetDiskObject((STRPTR)wa->wa_Name);
        if (d) {
            UBYTE *v = (UBYTE *)FindToolType(d->do_ToolTypes, (STRPTR)"CX_PRIORITY");
            if (v) opt_pri = strtol((const char *)v, NULL, 10);
            v = (UBYTE *)FindToolType(d->do_ToolTypes, (STRPTR)"CX_POPUP");
            if (v) opt_popup = !is_no((const char *)v);
            FreeDiskObject(d);
        }
        CurrentDir(old);
    }
}

/* ---- the loop ---------------------------------------------------------------- */
static void cx_messages(void)
{
    CxMsg *m;
    while ((m = (CxMsg *)GetMsg(port)) != NULL) {
        ULONG type = CxMsgType(m);
        LONG id = CxMsgID(m);
        struct InputEvent *ie = type == CXM_IEVENT ? (struct InputEvent *)CxMsgData(m) : NULL;
        BOOL again = ie && (ie->ie_Qualifier & IEQUALIFIER_REPEAT);
        ReplyMsg((struct Message *)m);
        if (again) continue;                     /* still held down */
        if (type == CXM_IEVENT) {
            if (id == EVT_PASTE) paste_start();
            else if (id == EVT_POP) gui_open();
            else if (id == EVT_SHOT) screenshot();
        } else if (type == CXM_COMMAND) switch (id) {
            case CXCMD_DISABLE:   ActivateCxObj(broker, FALSE); break;
            case CXCMD_ENABLE:    ActivateCxObj(broker, TRUE); break;
            case CXCMD_APPEAR:
            case CXCMD_UNIQUE:    gui_open(); break;
            case CXCMD_DISAPPEAR: gui_close(); break;
            case CXCMD_KILL:      quit = TRUE; break;
        }
    }
}

static void run(void)
{
    struct NewBroker nb;
    CxObj *custom;
    LONG sig = AllocSignal(-1), err = 0;
    if (sig < 0) return;
    drag.task = FindTask(NULL);
    drag.sig = 1UL << sig;
    port = CreateMsgPort();
    if (!port) { FreeSignal(sig); return; }

    memset(&nb, 0, sizeof(nb));
    nb.nb_Version = NB_VERSION;
    nb.nb_Name = (STRPTR)"AmiClip";
    nb.nb_Title = (STRPTR)AMICLIP_VERTITLE;
    nb.nb_Descr = (STRPTR)GS(MSG_CX_DESCR);
    nb.nb_Unique = NBU_UNIQUE | NBU_NOTIFY;      /* started again: show the window */
    nb.nb_Flags = COF_SHOW_HIDE;
    nb.nb_Pri = (BYTE)opt_pri;
    nb.nb_Port = port;
    broker = CxBroker(&nb, &err);
    if (broker) {
        custom = CxCustom(input_action, 0);
        if (custom) AttachCxObj(broker, custom);
        if (custom && !CxObjError(broker)) {
            BOOL ok = hotkeys_set();
            ActivateCxObj(broker, TRUE);
            if (opt_popup || !ok) gui_open();
            if (!ok) gui_error(GS(MSG_ERR_HOTKEY));
            while (!quit) {
                ULONG got, mask = drag.sig | (1UL << port->mp_SigBit) | gui_mask() | SIGBREAKF_CTRL_C;
                got = pasting ? SetSignal(0, mask) & mask : Wait(mask);
                if (got & SIGBREAKF_CTRL_C) quit = TRUE;
                if (got & drag.sig) drag_signal();
                if (drag.paste) { drag.paste = FALSE; paste_start(); }
                cx_messages();
                gui_events();
                paste_step();
            }
            if (pasting) paste_start();          /* this stops it */
        }
        ActivateCxObj(broker, FALSE);
        gui_close();
        DeleteCxObjAll(broker);                  /* from here on input_action is not called */
        drag.state = ST_EAT;
        drag_signal();                           /* no frame stays behind */
    }
    {
        struct Message *m;
        while ((m = GetMsg(port)) != NULL) ReplyMsg(m);
    }
    DeleteMsgPort(port);
    FreeSignal(sig);
}

static LONG amiclip_main(void)
{
    LONG rc = 20;
    { const char *volatile keep = amiclip_ver; (void)*keep; }
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase       = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    LayersBase    = OpenLibrary("layers.library", 37);
    GadToolsBase  = OpenLibrary("gadtools.library", 37);
    CxBase        = OpenLibrary("commodities.library", 37);
    IFFParseBase  = OpenLibrary("iffparse.library", 37);
    KeymapBase    = OpenLibrary("keymap.library", 37);
    IconBase      = OpenLibrary("icon.library", 37);
    CyberGfxBase  = OpenLibrary("cybergraphics.library", 40);      /* only there with RTG */
    LocaleOpen();
    if (IntuitionBase && GfxBase && LayersBase && GadToolsBase && CxBase && IFFParseBase && KeymapBase) {
        rc = 0;
        options();
        prefs_load();
        if (!quit) run();
    }
    LocaleClose();
    if (CyberGfxBase)  CloseLibrary(CyberGfxBase);
    if (IconBase)      CloseLibrary(IconBase);
    if (KeymapBase)    CloseLibrary(KeymapBase);
    if (IFFParseBase)  CloseLibrary(IFFParseBase);
    if (CxBase)        CloseLibrary(CxBase);
    if (GadToolsBase)  CloseLibrary(GadToolsBase);
    if (LayersBase)    CloseLibrary(LayersBase);
    if (GfxBase)       CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)DOSBase);
    return rc;
}

/* Our own stack: Workbench gives 4 KB, and paths live on the stack. */
#define OWN_STACK_SIZE (24UL * 1024UL)
extern LONG RunOnStack(struct StackSwapStruct *sss, LONG (*fn)(void));

int main(void)
{
    struct StackSwapStruct sss;
    UBYTE *stk;
    LONG rc;
    SysBase = *((struct ExecBase **)4UL);
    stk = (UBYTE *)AllocMem(OWN_STACK_SIZE, MEMF_PUBLIC);
    if (!stk) return 20;
    sss.stk_Lower   = stk;
    sss.stk_Upper   = (ULONG)(stk + OWN_STACK_SIZE);
    sss.stk_Pointer = (APTR)sss.stk_Upper;
    rc = RunOnStack(&sss, amiclip_main);
    FreeMem(stk, OWN_STACK_SIZE);
    return (int)rc;
}
