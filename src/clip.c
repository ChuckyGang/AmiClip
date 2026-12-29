/* clip.c - the clipboard (unit 0, FTXT like every other program), and typing
 * it into the active window. */
#include "amiclip.h"
#include <libraries/iffparse.h>
#include <libraries/commodities.h>
#include <devices/clipboard.h>
#include <proto/iffparse.h>
#include <proto/commodities.h>
#include <proto/keymap.h>
#include "cliphandle.h"

#define ID_FTXT MAKE_ID('F','T','X','T')
#define ID_CHRS MAKE_ID('C','H','R','S')

struct Library *IFFParseBase, *KeymapBase;
BOOL pasting;

static struct IFFHandle *clip_open(LONG mode)
{
    struct IFFHandle *iff = AllocIFF();
    if (!iff) return NULL;
    iff->iff_Stream = (ULONG)ch_open(PRIMARY_CLIP);
    if (iff->iff_Stream) {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, mode)) return iff;
        ch_close((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return NULL;
}

static void clip_close(struct IFFHandle *iff)
{
    CloseIFF(iff);
    ch_close((struct ClipboardHandle *)iff->iff_Stream);
    FreeIFF(iff);
}

BOOL clip_put(const char *text, ULONG len)
{
    struct IFFHandle *iff = clip_open(IFFF_WRITE);
    BOOL ok;
    if (!iff) return FALSE;
    ok = !PushChunk(iff, ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) &&
         !PushChunk(iff, 0, ID_CHRS, IFFSIZE_UNKNOWN) &&
         WriteChunkBytes(iff, (APTR)text, (LONG)len) == (LONG)len &&
         !PopChunk(iff) && !PopChunk(iff);
    clip_close(iff);
    return ok;
}

static UBYTE *clip_get(ULONG *len)
{
    struct IFFHandle *iff = clip_open(IFFF_READ);
    UBYTE *t = NULL;
    *len = 0;
    if (!iff) return NULL;
    if (!StopChunk(iff, ID_FTXT, ID_CHRS))
        while (!ParseIFF(iff, IFFPARSE_SCAN)) {
            struct ContextNode *cn = CurrentChunk(iff);
            UBYTE *n;
            LONG got;
            if (!cn || cn->cn_Size <= 0) continue;
            n = (UBYTE *)mem_alloc(*len + (ULONG)cn->cn_Size + 1);
            if (!n) break;
            if (t) { memcpy(n, t, *len); mem_free(t); }
            t = n;
            got = ReadChunkBytes(iff, t + *len, cn->cn_Size);
            if (got > 0) *len += (ULONG)got;
        }
    clip_close(iff);
    return t;
}

/* ---- typing ---------------------------------------------------------------- */
static UBYTE *ptext;
static ULONG plen, ppos;

static void paste_stop(void) { mem_free(ptext); ptext = NULL; pasting = FALSE; }

void paste_start(void)
{
    if (pasting) { paste_stop(); return; }
    ptext = clip_get(&plen);
    ppos = 0;
    if (ptext && plen) pasting = TRUE;
    else { paste_stop(); gui_status(GS(MSG_ST_EMPTY)); DisplayBeep(NULL); }
}

/* A few characters, then a pause: the program has to keep up. */
void paste_step(void)
{
    static const UBYTE count[3] = { 16, 4, 1 }, ticks[3] = { 1, 2, 5 };
    LONG n = count[prefs.speed];
    if (!pasting) return;
    while (n-- > 0 && ppos < plen) {
        struct InputEvent ie[2];
        UBYTE c = ptext[ppos++];
        memset(ie, 0, sizeof(ie));
        ie[0].ie_Class = IECLASS_RAWKEY;
        if (c == '\r') { if (ppos < plen && ptext[ppos] == '\n') ppos++; c = '\n'; }
        if (c == '\n') ie[0].ie_Code = 0x44;                          /* Return */
        else if (c == '\t') ie[0].ie_Code = 0x42;
        else if (c == 0xA0) { if (!InvertKeyMap(' ', &ie[0], NULL)) continue; }
        else if (c < 32 || !InvertKeyMap(c, &ie[0], NULL)) continue;  /* no such key */
        ie[1] = ie[0];
        ie[1].ie_Code |= IECODE_UP_PREFIX;
        ie[0].ie_NextEvent = &ie[1];
        ie[1].ie_NextEvent = NULL;
        AddIEvents(ie);
    }
    if (ppos >= plen) paste_stop();
    else Delay(ticks[prefs.speed]);
}
