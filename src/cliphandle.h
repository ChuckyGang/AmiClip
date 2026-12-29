/*
 * cliphandle.h - OpenClipboard() and CloseClipboard(), done right.
 *
 * iffparse.library before V39 (OS 2.x) does not initialise the two message
 * ports of the handle; when another program uses the clipboard at the same
 * moment, a reply goes to such a port and the machine crashes (autodoc of
 * OpenClipboard, BUGS).  So the handle is made here, for every version.
 */
#ifndef CLIPHANDLE_H
#define CLIPHANDLE_H

#include <exec/memory.h>
#include <exec/ports.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>

static BOOL ch_port(struct MsgPort *p)
{
    struct List *l = &p->mp_MsgList;
    LONG sig = AllocSignal(-1);
    if (sig < 0) return FALSE;
    p->mp_Node.ln_Type = NT_MSGPORT;
    p->mp_Flags = PA_SIGNAL;
    p->mp_SigBit = (UBYTE)sig;
    p->mp_SigTask = FindTask(NULL);
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = NULL;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
    return TRUE;
}

static void ch_close(struct ClipboardHandle *ch)
{
    if (!ch) return;
    if (ch->cbh_Req.io_Device) CloseDevice((struct IORequest *)&ch->cbh_Req);
    if (ch->cbh_CBport.mp_SigTask) FreeSignal(ch->cbh_CBport.mp_SigBit);
    if (ch->cbh_SatisfyPort.mp_SigTask) FreeSignal(ch->cbh_SatisfyPort.mp_SigBit);
    FreeVec(ch);
}

static struct ClipboardHandle *ch_open(ULONG unit)
{
    struct ClipboardHandle *ch = (struct ClipboardHandle *)AllocVec(sizeof(*ch), MEMF_PUBLIC | MEMF_CLEAR);
    if (!ch) return NULL;
    ch->cbh_Req.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    ch->cbh_Req.io_Message.mn_ReplyPort = &ch->cbh_CBport;
    ch->cbh_Req.io_Message.mn_Length = sizeof(ch->cbh_Req);
    if (ch_port(&ch->cbh_CBport) && ch_port(&ch->cbh_SatisfyPort) &&
        !OpenDevice((STRPTR)"clipboard.device", unit, (struct IORequest *)&ch->cbh_Req, 0)) return ch;
    ch->cbh_Req.io_Device = NULL;
    ch_close(ch);
    return NULL;
}

#endif
