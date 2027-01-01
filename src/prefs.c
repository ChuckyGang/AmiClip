/* prefs.c - the settings: a small text file, ENV: for now, ENVARC: for ever. */
#include "amiclip.h"
#include <dos/dos.h>

Prefs prefs;
#define NAME "AmiClip.prefs"

static const char *const keys[] = {
    "TEXTQUAL", "TEXTBUTTON", "PICQUAL", "PICBUTTON", "PASTEKEY", "POPKEY", "SPEED", "ASK", "DRAWER", "SHOTKEY",
    "PASTEQUAL", "PASTEBUTTON"
};

static void defaults(Prefs *p)
{
    memset(p, 0, sizeof(*p));
    p->qual[MODE_TEXT] = Q_CTRL;
    p->qual[MODE_PICTURE] = Q_CTRL | Q_SHIFT;
    p->qual[MODE_PASTE] = Q_CTRL;
    p->button[MODE_PASTE] = BUT_RIGHT;
    str_copy(p->pastekey, "control shift v", sizeof(p->pastekey));
    str_copy(p->popkey, "control shift c", sizeof(p->popkey));
    str_copy(p->shotkey, "control shift s", sizeof(p->shotkey));
    p->speed = 0;
    p->ask = 1;
    str_copy(p->drawer, "RAM:", sizeof(p->drawer));
}

static ULONG num(const char *s, ULONG max, ULONG old) { ULONG v = strtoul(s, NULL, 10); return v <= max && *s >= '0' && *s <= '9' ? v : old; }

void prefs_load(void)
{
    char b[400];
    BPTR f;
    LONG m;
    Prefs *p = &prefs;
    defaults(p);
    f = Open((STRPTR)"ENV:" NAME, MODE_OLDFILE);
    if (!f) f = Open((STRPTR)"ENVARC:" NAME, MODE_OLDFILE);
    if (!f) return;
    while (FGets(f, (STRPTR)b, sizeof(b) - 1)) {
        ULONG n = strlen(b), i, k;
        while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
        for (i = 0; b[i] && b[i] != '='; i++) ;
        if (!b[i]) continue;
        b[i++] = 0;
        for (k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) if (!strcmp(b, keys[k])) break;
        switch (k) {
        case 0: case 2: p->qual[k / 2] = (UBYTE)num(b + i, 31, p->qual[k / 2]); break;
        case 1: case 3: p->button[k / 2] = (UBYTE)num(b + i, 2, p->button[k / 2]); break;
        case 4: str_copy(p->pastekey, b + i, sizeof(p->pastekey)); break;
        case 5: str_copy(p->popkey, b + i, sizeof(p->popkey)); break;
        case 6: p->speed = (UBYTE)num(b + i, 2, p->speed); break;
        case 7: p->ask = (UBYTE)num(b + i, 1, p->ask); break;
        case 8: str_copy(p->drawer, b + i, sizeof(p->drawer)); break;
        case 9: str_copy(p->shotkey, b + i, sizeof(p->shotkey)); break;
        case 10: p->qual[MODE_PASTE] = (UBYTE)num(b + i, 31, p->qual[MODE_PASTE]); break;
        case 11: p->button[MODE_PASTE] = (UBYTE)num(b + i, BUT_OFF, p->button[MODE_PASTE]); break;
        }
    }
    Close(f);
    /* never take the bare mouse button away */
    if (!p->qual[0] && p->button[0] != BUT_MIDDLE) p->qual[0] = Q_CTRL;
    if (!p->qual[1] && p->button[1] != BUT_MIDDLE) p->qual[1] = Q_CTRL | Q_SHIFT;
    if (!p->qual[MODE_PASTE] && p->button[MODE_PASTE] != BUT_MIDDLE) p->qual[MODE_PASTE] = Q_CTRL;
    /* settings from before there was a paste button may use it for a copy */
    for (m = 0; m < MODE_PASTE; m++)
        if (p->qual[m] == p->qual[MODE_PASTE] && p->button[m] == p->button[MODE_PASTE]) p->button[MODE_PASTE] = BUT_OFF;
}

static BOOL write_to(const char *path, const Prefs *p)
{
    char b[700];
    BPTR f = Open((STRPTR)path, MODE_NEWFILE);
    BOOL ok;
    LONG n;
    if (!f) return FALSE;
    AD_SNPRINTF(b, "TEXTQUAL=%lu\nTEXTBUTTON=%lu\nPICQUAL=%lu\nPICBUTTON=%lu\nPASTEKEY=%s\nPOPKEY=%s\nSPEED=%lu\nASK=%lu\nDRAWER=%s\nSHOTKEY=%s\n"
                "PASTEQUAL=%lu\nPASTEBUTTON=%lu\n",
                (ULONG)p->qual[0], (ULONG)p->button[0], (ULONG)p->qual[1], (ULONG)p->button[1],
                p->pastekey, p->popkey, (ULONG)p->speed, (ULONG)p->ask, p->drawer, p->shotkey,
                (ULONG)p->qual[MODE_PASTE], (ULONG)p->button[MODE_PASTE]);
    n = (LONG)strlen(b);
    ok = Write(f, b, n) == n;
    if (!Close(f)) ok = FALSE;
    return ok;
}

BOOL prefs_save(const Prefs *p, BOOL permanent)
{
    BOOL ok = write_to("ENV:" NAME, p);
    if (permanent && !write_to("ENVARC:" NAME, p)) ok = FALSE;
    return ok;
}
