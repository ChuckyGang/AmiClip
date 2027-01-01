/* clip.c - the clipboard (unit 0, FTXT like every other program), and typing
 * it into the active window. */
#include "amiclip.h"
#include <libraries/iffparse.h>
#include <devices/clipboard.h>
#include <devices/input.h>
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

static struct MsgPort  *iport;
static struct IOStdReq *ireq;                    /* input.device, open while pasting */

static void input_close(void)
{
    if (ireq) {
        if (ireq->io_Device) CloseDevice((struct IORequest *)ireq);
        DeleteIORequest((struct IORequest *)ireq);
        ireq = NULL;
    }
    if (iport) { DeleteMsgPort(iport); iport = NULL; }
}

static BOOL input_open(void)
{
    iport = CreateMsgPort();
    ireq = iport ? (struct IOStdReq *)CreateIORequest(iport, sizeof(*ireq)) : NULL;
    if (ireq && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)ireq, 0)) return TRUE;
    if (ireq) ireq->io_Device = NULL;
    input_close();
    return FALSE;
}

/* Comes back when every input handler has seen the event.  AddIEvents() does
 * not: it collects events until the next one from the hardware, and then they
 * arrive all at once.  KingCON keeps 7 characters of that and loses the rest. */
static void key(struct InputEvent *ie)
{
    ireq->io_Command = IND_WRITEEVENT;
    ireq->io_Flags = 0;
    ireq->io_Data = (APTR)ie;
    ireq->io_Length = sizeof(*ie);
    DoIO((struct IORequest *)ireq);
}

static void paste_stop(void) { input_close(); mem_free(ptext); ptext = NULL; pasting = FALSE; }

void paste_start(void)
{
    if (pasting) { paste_stop(); return; }
    ptext = clip_get(&plen);
    ppos = 0;
    if (ptext && plen) {
        if (input_open()) pasting = TRUE;
        else { paste_stop(); gui_status(GS(MSG_ERR_MEMORY)); DisplayBeep(NULL); }
    } else { paste_stop(); gui_status(GS(MSG_ST_EMPTY)); DisplayBeep(NULL); }
}

/* A few characters, then a pause: the program has to keep up. */
void paste_step(void)
{
    static const UBYTE count[3] = { 4, 2, 1 }, ticks[3] = { 1, 2, 5 };
    LONG n = count[prefs.speed];
    if (!pasting) return;
    while (n-- > 0 && ppos < plen) {
        struct InputEvent ie;
        UBYTE c = ptext[ppos++];
        memset(&ie, 0, sizeof(ie));
        ie.ie_Class = IECLASS_RAWKEY;
        if (c == '\r') { if (ppos < plen && ptext[ppos] == '\n') ppos++; c = '\n'; }
        if (c == '\n') ie.ie_Code = 0x44;                          /* Return */
        else if (c == '\t') ie.ie_Code = 0x42;
        else if (c == 0xA0) { if (!InvertKeyMap(' ', &ie, NULL)) continue; }
        else if (c < 32 || !InvertKeyMap(c, &ie, NULL)) continue;  /* no such key */
        key(&ie);
        ie.ie_NextEvent = NULL;
        ie.ie_Code |= IECODE_UP_PREFIX;
        key(&ie);
    }
    if (ppos >= plen) paste_stop();
    else Delay(ticks[prefs.speed]);
}
