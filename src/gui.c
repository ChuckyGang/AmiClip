/* gui.c - the settings window. GadTools, OS 2.04 and up, any font. */
#include "amiclip.h"
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include "gt_compat.h"

struct Library *AslBase;

enum { G_QUAL = 1, G_BUT = 20, G_DRAWER = 30, G_PICK, G_ASK, G_PASTE, G_SPEED, G_POP, G_SHOT,
       G_STATUS, G_SAVE, G_USE, G_CANCEL, G_QUIT };

static struct Window *win;
static struct Screen *scr;
static APTR vi;
static struct Gadget *glist, *gq[MODE_COUNT][Q_COUNT], *gbut[MODE_COUNT], *gdrawer, *gask, *gpaste, *gspeed, *gpop, *gshot, *gstat;
static struct Menu *menu;
static struct TextAttr *font;
static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT };
static Prefs ed;                                 /* what the window shows */
static char status[160];
static STRPTR lbut[4], lpaste[5], lspeed[4];
static BOOL tight;                               /* low rows, for a screen of 200 lines */

static LONG fw(const char *s)
{
    struct IntuiText it;
    memset(&it, 0, sizeof(it));
    it.ITextFont = font;
    it.IText = (STRPTR)s;
    return IntuiTextLength(&it);
}
static LONG max2(LONG a, LONG b) { return a > b ? a : b; }

static struct Gadget *mk(struct Gadget *prev, ULONG kind, const char *label, UWORD id, ULONG flags,
                         LONG x, LONG y, LONG w, LONG h, ULONG t1, ULONG d1, ULONG t2, ULONG d2)
{
    struct NewGadget ng;
    struct TagItem t[3];
    if (!prev) return NULL;
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = font;
    ng.ng_LeftEdge = (WORD)x; ng.ng_TopEdge = (WORD)y; ng.ng_Width = (WORD)w; ng.ng_Height = (WORD)h;
    ng.ng_GadgetText = (UBYTE *)label;
    ng.ng_GadgetID = id;
    ng.ng_Flags = flags;
    tag(&t[0], t1 ? t1 : TAG_IGNORE, d1);
    tag(&t[1], t2 ? t2 : TAG_IGNORE, d2);
    tag(&t[2], TAG_DONE, 0);
    return CreateGadgetA(kind, prev, &ng, t);
}

/* Builds the gadgets; w and h are the inside of the window. */
static BOOL layout(LONG bl, LONG bt, LONG *w, LONG *h)
{
    static const LONG qmsg[Q_COUNT] = { MSG_Q_CTRL, MSG_Q_SHIFT, MSG_Q_ALT, MSG_Q_LAMIGA, MSG_Q_RAMIGA };
    static const LONG mmsg[MODE_COUNT] = { MSG_L_TEXT, MSG_L_PICTURE, MSG_L_PASTEBUT };
    static const LONG bmsg[4] = { MSG_SAVE, MSG_USE, MSG_CANCEL, MSG_QUIT };
    LONG fh = font->ta_YSize, gh = fh + (tight ? 4 : 6), rh = max2(gh, CHECKBOX_HEIGHT) + 3, gap = 8;
    LONG lw, cw = CHECKBOX_WIDTH, bw, x, y, i, m, total, sw, right;
    struct Gadget *g;

    lw = max2(fw(GS(MSG_L_TEXT)), max2(fw(GS(MSG_L_PICTURE)), fw(GS(MSG_L_PASTEBUT))));
    lw = max2(lw, max2(fw(GS(MSG_L_DRAWER)), max2(fw(GS(MSG_L_PASTE)), max2(fw(GS(MSG_L_POP)), fw(GS(MSG_L_SHOT)))))) + gap;
    for (i = 0; i < Q_COUNT; i++) cw = max2(cw, fw(GS(qmsg[i])));
    cw += gap;
    for (bw = 0, i = 0; i < 4; i++) bw = max2(bw, fw(lpaste[i]));
    for (sw = 0, i = 0; i < 3; i++) sw = max2(sw, fw(lspeed[i]));
    bw = max2(bw + 36, fw(GS(MSG_H_BUTTON)));
    sw += 36;
    total = lw + cw * Q_COUNT + bw;
    total = max2(total, lw + fw("MMMMMMMMMMMMMMMMMM") + gap + fw(GS(MSG_L_SPEED)) + gap + sw);
    for (x = 0, i = 0; i < 4; i++) x = max2(x, fw(GS(bmsg[i])) + 16);
    total = max2(total, x * 4 + gap * 3);
    *w = total + gap * 2;

    glist = NULL;
    if (!(g = CreateContext(&glist))) return FALSE;
    x = bl + gap; y = bt + 4; right = x + total;

    /* the table: which keys, which button */
    for (i = 0; i < Q_COUNT; i++) g = mk(g, TEXT_KIND, NULL, 0, 0, x + lw + cw * i, y, cw, fh + 2, GTTX_Text, (ULONG)GS(qmsg[i]), 0, 0);
    g = mk(g, TEXT_KIND, NULL, 0, 0, x + lw + cw * Q_COUNT, y, bw, fh + 2, GTTX_Text, (ULONG)GS(MSG_H_BUTTON), 0, 0);
    y += fh + 4;
    for (m = 0; m < MODE_COUNT; m++, y += rh) {
        g = mk(g, TEXT_KIND, NULL, 0, 0, x, y + (rh - 3 - fh) / 2, lw, fh + 2, GTTX_Text, (ULONG)GS(mmsg[m]), 0, 0);
        for (i = 0; i < Q_COUNT; i++)
            g = gq[m][i] = mk(g, CHECKBOX_KIND, NULL, (UWORD)(G_QUAL + m * Q_COUNT + i), 0, x + lw + cw * i, y + (rh - 3 - CHECKBOX_HEIGHT) / 2,
                              CHECKBOX_WIDTH, CHECKBOX_HEIGHT, GTCB_Checked, (ed.qual[m] >> i) & 1, 0, 0);
        g = gbut[m] = mk(g, CYCLE_KIND, NULL, (UWORD)(G_BUT + m), 0, x + lw + cw * Q_COUNT, y, bw, gh,
                         GTCY_Labels, (ULONG)(m == MODE_PASTE ? lpaste : lbut), GTCY_Active, ed.button[m]);
    }
    y += 4;
    i = fw("...") + 16;
    g = gdrawer = mk(g, STRING_KIND, GS(MSG_L_DRAWER), G_DRAWER, PLACETEXT_LEFT, x + lw, y, total - lw - i - 2, gh,
                     GTST_String, (ULONG)ed.drawer, GTST_MaxChars, sizeof(ed.drawer) - 1);
    g = mk(g, BUTTON_KIND, "...", G_PICK, PLACETEXT_IN, right - i, y, i, gh, 0, 0, 0, 0);
    y += gh + 3;
    g = gask = mk(g, CHECKBOX_KIND, GS(MSG_L_ASK), G_ASK, PLACETEXT_RIGHT, x + lw, y + (rh - 3 - CHECKBOX_HEIGHT) / 2, CHECKBOX_WIDTH, CHECKBOX_HEIGHT,
                  GTCB_Checked, ed.ask, 0, 0);
    y += rh + 4;
    i = right - sw - gap - fw(GS(MSG_L_SPEED)) - gap - (x + lw);
    g = gpaste = mk(g, STRING_KIND, GS(MSG_L_PASTE), G_PASTE, PLACETEXT_LEFT, x + lw, y, i, gh,
                    GTST_String, (ULONG)ed.pastekey, GTST_MaxChars, sizeof(ed.pastekey) - 1);
    g = gspeed = mk(g, CYCLE_KIND, GS(MSG_L_SPEED), G_SPEED, PLACETEXT_LEFT, right - sw, y, sw, gh,
                    GTCY_Labels, (ULONG)lspeed, GTCY_Active, ed.speed);
    y += gh + 3;
    g = gpop = mk(g, STRING_KIND, GS(MSG_L_POP), G_POP, PLACETEXT_LEFT, x + lw, y, i, gh,
                  GTST_String, (ULONG)ed.popkey, GTST_MaxChars, sizeof(ed.popkey) - 1);
    y += gh + 3;
    g = gshot = mk(g, STRING_KIND, GS(MSG_L_SHOT), G_SHOT, PLACETEXT_LEFT, x + lw, y, i, gh,
                   GTST_String, (ULONG)ed.shotkey, GTST_MaxChars, sizeof(ed.shotkey) - 1);
    y += gh + 7;
    g = gstat = mk(g, TEXT_KIND, NULL, G_STATUS, 0, x, y, total, fh + 4, GTTX_Text, (ULONG)status, GTTX_Border, TRUE);
    y += fh + 4 + 6;
    i = (total - gap * 3) / 4;
    for (m = 0; m < 4; m++)
        g = mk(g, BUTTON_KIND, GS(bmsg[m]), (UWORD)(G_SAVE + m), PLACETEXT_IN, m == 3 ? right - i : x + m * (i + gap), y, i, gh, 0, 0, 0, 0);
    y += gh + 4;
    *h = y - bt;
    return g != NULL;
}

static void status_fit(void)
{
    /* the line is as wide as the window: longer text would be drawn past it */
    ULONG n = strlen(status);
    if (!gstat) return;
    while (n && fw(status) > gstat->Width - 8) status[--n] = 0;
}

void gui_status(const char *s)
{
    struct TagItem t[2];
    str_copy(status, s, sizeof(status));
    if (!win) return;
    status_fit();
    tag(&t[0], GTTX_Text, (ULONG)status);
    tag(&t[1], TAG_DONE, 0);
    GT_SetGadgetAttrsA(gstat, win, NULL, t);
}

static LONG ask(const char *body, const char *buttons)
{
    struct EasyStruct es;
    es.es_StructSize   = sizeof(es);
    es.es_Flags        = 0;
    es.es_Title        = (UBYTE *)AMICLIP_VERTITLE;
    es.es_TextFormat   = (UBYTE *)"%s";          /* a path may hold a % */
    es.es_GadgetFormat = (UBYTE *)buttons;
    return EasyRequestArgs(win, &es, NULL, (APTR)&body);
}

void gui_error(const char *s) { ask(s, GS(MSG_OK)); }

BOOL gui_open(void)
{
    static struct NewMenu nm[] = {
        { NM_TITLE, NULL, NULL, 0, 0, NULL },
        { NM_ITEM,  NULL, (STRPTR)"?", 0, 0, (APTR)1 },
        { NM_ITEM,  NM_BARLABEL, NULL, 0, 0, NULL },
        { NM_ITEM,  NULL, (STRPTR)"H", 0, 0, (APTR)2 },
        { NM_ITEM,  NULL, (STRPTR)"Q", 0, 0, (APTR)3 },
        { NM_END,   NULL, NULL, 0, 0, NULL }
    };
    struct TagItem t[14];
    LONG w = 0, h = 0, n = 0, bt, i, tries;
    if (win) { WindowToFront(win); ActivateWindow(win); return TRUE; }
    ed = prefs;
    lbut[0] = GS(MSG_B_LEFT); lbut[1] = GS(MSG_B_MIDDLE); lbut[2] = GS(MSG_B_RIGHT); lbut[3] = NULL;
    for (i = 0; i < 3; i++) lpaste[i] = lbut[i];
    lpaste[3] = GS(MSG_B_OFF); lpaste[4] = NULL;
    lspeed[0] = GS(MSG_SP_FAST); lspeed[1] = GS(MSG_SP_NORMAL); lspeed[2] = GS(MSG_SP_SLOW); lspeed[3] = NULL;
    if (!status[0]) str_copy(status, GS(MSG_ST_READY), sizeof(status));
    if (!(scr = LockPubScreen(NULL))) return FALSE;
    vi = GetVisualInfoA(scr, NULL);
    bt = scr->WBorTop + scr->Font->ta_YSize + 1;
    /* the screen's font, or topaz 8 when that gets too big for the screen */
    for (tries = 0; vi && tries < 3; tries++) {
        tight = tries == 2;
        font = tries ? &topaz : scr->Font;
        if (layout(scr->WBorLeft, bt, &w, &h) &&
            (tries == 2 || (w + scr->WBorLeft + scr->WBorRight <= scr->Width && h + bt + scr->WBorBottom <= scr->Height))) break;
        FreeGadgets(glist);
        glist = NULL;
    }
    if (!glist) { gui_close(); return FALSE; }
    status_fit();
    {
        struct TagItem st[2];
        tag(&st[0], GTTX_Text, (ULONG)status); tag(&st[1], TAG_DONE, 0);
        GT_SetGadgetAttrsA(gstat, NULL, NULL, st);
    }
    nm[0].nm_Label = (STRPTR)GS(MSG_M_PROJECT);
    nm[1].nm_Label = (STRPTR)GS(MSG_M_ABOUT);
    nm[3].nm_Label = (STRPTR)GS(MSG_M_HIDE);
    nm[4].nm_Label = (STRPTR)GS(MSG_M_QUIT);
    menu = CreateMenusA(nm, NULL);
    if (menu) {
        struct TagItem mt[2];
        tag(&mt[0], GTMN_NewLookMenus, TRUE); tag(&mt[1], TAG_DONE, 0);
        LayoutMenusA(menu, vi, mt);
    }
    i = scr->Width - w; tag(&t[n++], WA_Left, (ULONG)(i > 0 ? i / 2 : 0));
    i = scr->Height - h - bt; tag(&t[n++], WA_Top, (ULONG)(i > 0 ? i / 2 : 0));
    tag(&t[n++], WA_InnerWidth, (ULONG)w);
    tag(&t[n++], WA_InnerHeight, (ULONG)h);
    tag(&t[n++], WA_AutoAdjust, TRUE);
    tag(&t[n++], WA_Title, (ULONG)AMICLIP_VERTITLE);
    tag(&t[n++], WA_Gadgets, (ULONG)glist);
    tag(&t[n++], WA_PubScreen, (ULONG)scr);
    tag(&t[n++], WA_NewLookMenus, TRUE);
    tag(&t[n++], WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_REFRESHWINDOW | STRINGIDCMP | CYCLEIDCMP | CHECKBOXIDCMP | BUTTONIDCMP);
    tag(&t[n++], WA_Flags, WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH);
    tag(&t[n++], TAG_DONE, 0);
    win = OpenWindowTagList(NULL, t);
    if (!win) { gui_close(); return FALSE; }
    GT_RefreshWindow(win, NULL);
    if (menu) SetMenuStrip(win, menu);
    return TRUE;
}

void gui_close(void)
{
    if (win) { ClearMenuStrip(win); CloseWindow(win); win = NULL; }
    if (menu) { FreeMenus(menu); menu = NULL; }
    if (glist) { FreeGadgets(glist); glist = NULL; }
    gstat = NULL;
    if (vi) { FreeVisualInfo(vi); vi = NULL; }
    if (scr) { UnlockPubScreen(NULL, scr); scr = NULL; }
}

ULONG gui_mask(void) { return win ? 1UL << win->UserPort->mp_SigBit : 0; }

static void set_str(struct Gadget *g, const char *s)
{
    struct TagItem t[2];
    tag(&t[0], GTST_String, (ULONG)s);
    tag(&t[1], TAG_DONE, 0);
    GT_SetGadgetAttrsA(g, win, NULL, t);
}
static const char *str(struct Gadget *g) { return (const char *)((struct StringInfo *)g->SpecialInfo)->Buffer; }

/* Reads the window and takes over the settings; FALSE when something is wrong. */
static BOOL take(BOOL permanent)
{
    LONG m, i;
    BOOL ok;
    for (m = 0; m < MODE_COUNT; m++) {
        ed.qual[m] = 0;
        for (i = 0; i < Q_COUNT; i++) if (gq[m][i]->Flags & GFLG_SELECTED) ed.qual[m] |= (UBYTE)(1 << i);
        if (!ed.qual[m] && ed.button[m] != BUT_MIDDLE && ed.button[m] != BUT_OFF) { gui_error(GS(MSG_ERR_NOQUAL)); return FALSE; }
    }
    for (m = 0; m < MODE_COUNT; m++) for (i = 0; i < m; i++)
        if (ed.qual[m] == ed.qual[i] && ed.button[m] == ed.button[i]) { gui_error(GS(MSG_ERR_SAME)); return FALSE; }
    ed.ask = (gask->Flags & GFLG_SELECTED) != 0;
    str_copy(ed.drawer, str(gdrawer), sizeof(ed.drawer));
    str_copy(ed.pastekey, str(gpaste), sizeof(ed.pastekey));
    str_copy(ed.popkey, str(gpop), sizeof(ed.popkey));
    str_copy(ed.shotkey, str(gshot), sizeof(ed.shotkey));
    if ((ed.pastekey[0] && !hotkey_ok(ed.pastekey)) || (ed.popkey[0] && !hotkey_ok(ed.popkey)) ||
        (ed.shotkey[0] && !hotkey_ok(ed.shotkey))) { gui_error(GS(MSG_ERR_HOTKEY)); return FALSE; }
    Forbid();                                    /* input_action reads them */
    prefs = ed;
    Permit();
    ok = hotkeys_set();
    if (!ok) gui_error(GS(MSG_ERR_HOTKEY));
    if (!prefs_save(&prefs, permanent)) { gui_error(GS(MSG_ERR_PREFS)); return FALSE; }
    return ok;
}

static void about(void)
{
    char b[400];
    AD_SNPRINTF(b, GS(MSG_ABOUT), AMICLIP_VERTITLE, AmiClip_BuildStamp, AMICLIP_URL);
    ask(b, GS(MSG_OK));
}

void gui_events(void)
{
    struct IntuiMessage *im;
    BOOL hide = FALSE;
    while (win && !hide && !quit && (im = GT_GetIMsg(win->UserPort)) != NULL) {
        ULONG cl = im->Class;
        UWORD code = im->Code, id = 0;
        if (cl == IDCMP_GADGETUP) id = ((struct Gadget *)im->IAddress)->GadgetID;
        GT_ReplyIMsg(im);
        if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, TRUE); }
        else if (cl == IDCMP_CLOSEWINDOW) hide = TRUE;
        else if (cl == IDCMP_MENUPICK) {
            while (code != MENUNULL && menu) {
                struct MenuItem *mi = ItemAddress(menu, code);
                if (!mi) break;
                switch ((ULONG)GTMENUITEM_USERDATA(mi)) {
                case 1: about(); break;
                case 2: hide = TRUE; break;
                case 3: quit = TRUE; break;
                }
                code = mi->NextSelect;
            }
        } else if (cl == IDCMP_GADGETUP) switch (id) {
            case G_BUT: case G_BUT + 1: case G_BUT + 2: ed.button[id - G_BUT] = (UBYTE)code; break;
            case G_SPEED:  ed.speed = (UBYTE)code; break;
            case G_PICK:   gui_ask_drawer(); break;
            case G_SAVE:   hide = take(TRUE); break;
            case G_USE:    hide = take(FALSE); break;
            case G_CANCEL: hide = TRUE; break;
            case G_QUIT:   quit = TRUE; break;
        }
    }
    if (hide) gui_close();
}

/* ---- file requesters ---------------------------------------------------------- */
static BOOL request(const char *title, char *drawer, ULONG dsize, char *file, ULONG fsize)
{
    struct FileRequester *fr;
    struct TagItem t[8];
    struct Screen *s;
    BOOL ok = FALSE;
    LONG n = 0;
    AslBase = OpenLibrary("asl.library", 37);
    if (!AslBase) { gui_error(GS(MSG_ERR_ASL)); return FALSE; }
    s = LockPubScreen(NULL);
    if (s) ScreenToFront(s);
    tag(&t[n++], ASLFR_TitleText, (ULONG)title);
    tag(&t[n++], ASLFR_InitialDrawer, (ULONG)drawer);
    tag(&t[n++], win ? ASLFR_Window : TAG_IGNORE, (ULONG)win);
    if (AslBase->lib_Version >= 38) {
        tag(&t[n++], win ? TAG_IGNORE : ASLFR_Screen, (ULONG)s);
        tag(&t[n++], ASLFR_DoSaveMode, file != NULL);
        tag(&t[n++], ASLFR_DrawersOnly, file == NULL);
    }
    tag(&t[n++], file ? ASLFR_InitialFile : TAG_IGNORE, (ULONG)file);
    tag(&t[n++], TAG_DONE, 0);
    fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, t);
    if (fr) {
        if (AslRequest(fr, NULL)) {
            str_copy(drawer, (const char *)fr->fr_Drawer, dsize);
            if (file) str_copy(file, (const char *)fr->fr_File, fsize);
            ok = !file || file[0];
        }
        FreeAslRequest(fr);
    }
    if (s) UnlockPubScreen(NULL, s);
    CloseLibrary(AslBase);
    AslBase = NULL;
    return ok;
}

BOOL gui_ask_file(char *path, ULONG size)
{
    char drawer[256], file[108], text[420];
    BPTR l;
    STRPTR part = PathPart((STRPTR)path);
    str_copy(file, (const char *)FilePart((STRPTR)path), sizeof(file));
    str_copy(drawer, path, (ULONG)(part - (STRPTR)path) + 1 < sizeof(drawer) ? (ULONG)(part - (STRPTR)path) + 1 : sizeof(drawer));
    for (;;) {
        if (!request(GS(MSG_ASL_PICTURE), drawer, sizeof(drawer), file, sizeof(file))) return FALSE;
        str_copy(path, drawer, size);
        if (!AddPart((STRPTR)path, (STRPTR)file, size)) { gui_error(GS(MSG_ERR_LONG)); continue; }
        l = Lock((STRPTR)path, SHARED_LOCK);
        if (!l) break;
        UnLock(l);
        AD_SNPRINTF(text, GS(MSG_EXISTS), path);
        if (ask(text, GS(MSG_EXISTS_GADS))) break;
    }
    str_copy(prefs.drawer, drawer, sizeof(prefs.drawer));      /* the next one goes there too */
    return TRUE;
}

void gui_ask_drawer(void)
{
    char d[256];
    str_copy(d, str(gdrawer), sizeof(d));
    if (request(GS(MSG_ASL_DRAWER), d, sizeof(d), NULL, 0)) set_str(gdrawer, d);
}
