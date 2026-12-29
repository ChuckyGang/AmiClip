#ifndef VERSION_H
#define VERSION_H

#define AMICLIP_VERNUM   "0.1"
#define AMICLIP_VERDATE  "29.12.2026"      /* dd.mm.yyyy, update with VERNUM */
#define AMICLIP_VERSION  "V" AMICLIP_VERNUM
#define AMICLIP_VERTITLE "AmiClip " AMICLIP_VERSION
#define AMICLIP_URL      "https://github.com/ChuckyGang/AmiClip"
/* AmigaOS "Version" command string; defined in main.c (kept alive there). */
#define AMICLIP_VERSTRING "$VER: AmiClip " AMICLIP_VERNUM " (" AMICLIP_VERDATE ")"

/* Defined in build.c, recompiled on every build (see Makefile). */
extern const char AmiClip_BuildStamp[];

#endif
