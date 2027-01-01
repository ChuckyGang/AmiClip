/*
 * input.c - watches the mouse for "qualifier + button".
 *
 * input_action() is called by commodities.library in the context of
 * input.device, before Intuition sees the event.  It only notes what
 * happened and signals the main task: anything slow or anything that waits
 * would stop the mouse and the keyboard.
 */
#include "amiclip.h"
#include <libraries/commodities.h>
#include <proto/commodities.h>

Drag drag;

static UBYTE quals(UWORD q)
{
    UBYTE r = 0;
    if (q & IEQUALIFIER_CONTROL) r |= Q_CTRL;
    if (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) r |= Q_SHIFT;
    if (q & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) r |= Q_ALT;
    if (q & IEQUALIFIER_LCOMMAND) r |= Q_LAMIGA;
    if (q & IEQUALIFIER_RCOMMAND) r |= Q_RAMIGA;
    return r;
}

/* The frontmost screen under the pointer.  Safe here: screens change only
 * under IntuitionBase locks that input.device itself waits for. */
static struct Screen *screen_here(void)
{
    struct Screen *s;
    for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
        if (s->MouseX >= 0 && s->MouseY >= 0 && s->MouseX < s->Width && s->MouseY < s->Height) return s;
    return NULL;
}

/* What does this button start?  MODE_COUNT: none. */
static LONG mode_of(const struct InputEvent *ie)
{
    LONG m;
    UWORD down;
    UBYTE q = quals(ie->ie_Qualifier);
    if (ie->ie_Class != IECLASS_RAWMOUSE) return MODE_COUNT;
    if (ie->ie_Code == IECODE_LBUTTON) down = BUT_LEFT;
    else if (ie->ie_Code == IECODE_RBUTTON) down = BUT_RIGHT;
    else if (ie->ie_Code == IECODE_MBUTTON) down = BUT_MIDDLE;
    else return MODE_COUNT;
    for (m = 0; m < MODE_COUNT; m++) if (prefs.button[m] == down && prefs.qual[m] == q) break;
    return m;
}

static __attribute__((used)) void action(CxMsg *msg, CxObj *obj)
{
    struct InputEvent *ie;
    static UBYTE eaten;                          /* the window did not see this button go down */
    static BOOL paste;                           /* and it was for a paste */
    LONG m;
    (void)obj;
    if (CxMsgType(msg) != CXM_IEVENT) return;
    ie = (struct InputEvent *)CxMsgData(msg);
    if (!ie) return;
    if (eaten && ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (eaten | IECODE_UP_PREFIX)) {
        eaten = 0;
        DisposeCxMsg(msg);
        if (paste && drag.state != ST_DRAG) {
            drag.paste = TRUE;                   /* a drag that is being read comes first */
            Signal(drag.task, drag.sig);
        }
        paste = FALSE;
        return;
    }
    m = mode_of(ie);
    if (m == MODE_PASTE && drag.state != ST_DRAG && drag.state != ST_EAT) {
        eaten = (UBYTE)ie->ie_Code;
        paste = TRUE;
        DisposeCxMsg(msg);
        return;
    }
    /* Still at work on the last one: the window must not get this drag, a
     * console would mark its own text. */
    if (drag.state == ST_DONE || (drag.state == ST_IDLE && drag.busy)) {
        if (m < MODE_COUNT) { eaten = (UBYTE)ie->ie_Code; paste = FALSE; DisposeCxMsg(msg); }
        return;
    }

    if (drag.state == ST_IDLE) {
        struct Screen *s;
        if (m == MODE_COUNT || !(s = screen_here())) return;
        drag.scr = s;
        drag.sx = drag.ex = s->MouseX;
        drag.sy = drag.ey = s->MouseY;
        drag.mode = (UBYTE)m;
        drag.button = (UBYTE)ie->ie_Code;
        drag.state = ST_DRAG;
        Signal(drag.task, drag.sig);
        DisposeCxMsg(msg);
        return;
    }

    /* A drag is going on, or was cancelled with the button still down. */
    if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (drag.button | IECODE_UP_PREFIX)) {
        if (drag.state == ST_DRAG) {
            drag.ex = drag.scr->MouseX;
            drag.ey = drag.scr->MouseY;
            drag.state = ST_DONE;
        } else drag.state = ST_IDLE;
        DisposeCxMsg(msg);
        Signal(drag.task, drag.sig);
        return;
    }
    if ((ie->ie_Class == IECLASS_RAWKEY && (ie->ie_Code & 0x7f) == 0x45) ||          /* Esc */
        (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code != IECODE_NOBUTTON)) {      /* another button */
        drag.state = ST_EAT;
        DisposeCxMsg(msg);
    }
    Signal(drag.task, drag.sig);                 /* the mouse moved, or a timer tick */
}

/* Commodities passes the arguments on the stack; gcc's own calling convention
 * keeps every register but d0/d1/a0/a1, as it must be. */
__asm__(".text\n.globl input_action\ninput_action: jmp action\n");
