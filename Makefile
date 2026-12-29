# AmiClip - copy text and pictures from any window, AmigaOS 2.04+
#
# Toolchains supported (auto-detected, override with TOOLCHAIN=...):
#   bartman - m68k-amiga-elf-gcc (Bartman/Abyss VSCode extension), ELF + elf2hunk
#   bebbo   - m68k-amigaos-gcc   (Bebbo's amiga-gcc), native hunk output
#
#   make                      Amiga binary (out/AmiClip)
#   make test                 build the test program (test/README.md)
#   make TOOLCHAIN=bebbo AMIGA=/opt/amiga
#   make TOOLCHAIN=bartman BARTMAN=/path/to/bartman/bin/linux

BARTMAN ?= $(lastword $(sort $(wildcard $(HOME)/.vscode/extensions/bartmanabyss.amiga-debug-*/bin/linux)))
AMIGA   ?= /opt/amiga

ifeq ($(origin TOOLCHAIN),undefined)
  ifneq ($(wildcard $(BARTMAN)/opt/bin/m68k-amiga-elf-gcc),)
    TOOLCHAIN := bartman
  else ifneq ($(wildcard $(AMIGA)/bin/m68k-amigaos-gcc),)
    TOOLCHAIN := bebbo
  else
    TOOLCHAIN := bartman
  endif
endif

program = out/AmiClip

ifeq ($(TOOLCHAIN),bartman)
  CC       := $(BARTMAN)/opt/bin/m68k-amiga-elf-gcc
  AS       := $(BARTMAN)/opt/bin/m68k-amiga-elf-as
  OBJDUMP  := $(BARTMAN)/opt/bin/m68k-amiga-elf-objdump
  ELF2HUNK := $(BARTMAN)/elf2hunk
  SDKDIR   := $(BARTMAN)/opt/m68k-amiga-elf/sys-include

  TC_CCFLAGS     := -nostdlib
  TC_LDFLAGS     := -Wl,--emit-relocs,--gc-sections,-Ttext=0,-Map=$(program).map
  TC_SUPPORT_OBJ := obj/gcc8_c_support.o obj/gcc8_a_support.o
  NEED_ELF2HUNK  := 1
else ifeq ($(TOOLCHAIN),bebbo)
  CC       := $(AMIGA)/bin/m68k-amigaos-gcc
  AS       := $(AMIGA)/bin/m68k-amigaos-as
  OBJDUMP  := $(AMIGA)/bin/m68k-amigaos-objdump
  STRIP    := $(AMIGA)/bin/m68k-amigaos-strip
  SDKDIR   := $(AMIGA)/m68k-amigaos/ndk-include

  TC_CCFLAGS     := -noixemul
  TC_LDFLAGS     := -noixemul -Wl,--gc-sections,-Map=$(program).map
  TC_SUPPORT_OBJ :=
  NEED_ELF2HUNK  := 0
else
  $(error Unknown TOOLCHAIN '$(TOOLCHAIN)' - use bartman or bebbo)
endif

# -fno-tree-loop-distribute-patterns: without it gcc turns the byte loops
# in the freestanding strlen/memset into calls to themselves.
CCFLAGS = -g -MP -MMD -m68000 -O2 $(TC_CCFLAGS) \
          -Wall -Wextra -Wno-unused-function -Wno-volatile-register-var \
          -Wno-pointer-sign -Wno-stringop-truncation \
          -DNO_INLINE_STDARG \
          -fomit-frame-pointer -fno-tree-loop-distribution \
          -fno-tree-loop-distribute-patterns -fno-builtin \
          -fno-exceptions -ffunction-sections -fdata-sections \
          -Isrc -I$(SDKDIR)

# make DEBUG=1: every picture that is searched for text goes to T9: as well
ifdef DEBUG
  CCFLAGS += -DDEBUG
endif

ASFLAGS = -mcpu=68000 -g --register-prefix-optional -I$(SDKDIR)
LDFLAGS = $(TC_LDFLAGS)

$(shell mkdir -p obj out)

# Wipe stale objects when the toolchain changes (the .o files don't record
# which compiler made them; mixing Bebbo and Bartman objects links garbage).
TC_STAMP := obj/.toolchain
ifneq ($(shell cat $(TC_STAMP) 2>/dev/null),$(TOOLCHAIN))
  $(info Toolchain changed -> $(TOOLCHAIN); clearing stale objects)
  $(shell rm -f obj/*.o obj/*.d 2>/dev/null)
  $(shell echo $(TOOLCHAIN) > $(TC_STAMP))
endif

src_c   := $(wildcard src/*.c)
src_obj := $(addprefix obj/,$(patsubst src/%.c,%.o,$(src_c)))
objects := $(src_obj) $(TC_SUPPORT_OBJ)

# --- Localization (locale.library catalogs) ----------------------------------
# catalogs/AmiClip.cd is the single source of truth for translatable strings.
# It generates src/amiclip_strings.h (ids + built-in English defaults).
CD_FILE   := catalogs/AmiClip.cd
STRINGS_H := src/amiclip_strings.h
GENCAT    := support/gencat.py

.PHONY: all clean icon FORCE amiga strings test catalog-template catalog

amiga: all
all: $(program) $(program).info

# build.o embeds __DATE__/__TIME__ - force-rebuild every invocation.
obj/build.o: FORCE
FORCE:

$(STRINGS_H): $(CD_FILE) $(GENCAT)
	$(info Generating $@ from $<)
	@python3 $(GENCAT) header $< $@

# Every object depends on the generated header (pulled in via locale_support.h).
$(src_obj): $(STRINGS_H)

# Regenerate the string header on demand.
strings: $(STRINGS_H)

# Emit a fresh translation template:  make catalog-template LANG=deutsch
LANG ?= deutsch
catalog-template:
	@python3 $(GENCAT) ct $(CD_FILE) catalogs/$(LANG).ct $(LANG)
catalog-update:
	@python3 $(GENCAT) update $(CD_FILE) catalogs/$(LANG).ct catalogs/$(LANG).ct.new
	@mv catalogs/$(LANG).ct.new catalogs/$(LANG).ct
catalog-check:
	@python3 $(GENCAT) check $(CD_FILE) catalogs/$(LANG).ct
catalog:
	@mkdir -p catalogs/$(LANG)
	@python3 $(GENCAT) catalog $(CD_FILE) catalogs/$(LANG).ct catalogs/$(LANG)/AmiClip.catalog
.PHONY: catalog-update catalog-check

# The Amiga test program: it drives the mouse and checks the clipboard.
test: out/cliptest

obj/cliptest.o: test/cliptest.c
	@$(CC) $(CCFLAGS) -c -o $@ $<
out/cliptest: obj/cliptest.o obj/clib.o obj/gcc_runtime.o $(TC_SUPPORT_OBJ)
	@$(CC) $(CCFLAGS) -Wl,--emit-relocs,--gc-sections,-Ttext=0 $^ -o $@.elf
	@$(ELF2HUNK) $@.elf $@

icon: $(program).info

# The archive, from what is in out/ (does not compile anything; the release
# job uses it too).
LHA ?= out/AmiClip.lha
lha:
	@python3 $(GENCAT) ct $(CD_FILE) obj/AmiClip.ct yourlanguage
	@python3 support/make_lha.py $(LHA) \
	    AmiClip/AmiClip:$(program) \
	    AmiClip/AmiClip.info:$(program).info \
	    AmiClip/README.md:README.md \
	    AmiClip/LICENSE:LICENSE \
	    AmiClip/Catalogs/AmiClip.cd:$(CD_FILE) \
	    AmiClip/Catalogs/AmiClip.ct:obj/AmiClip.ct \
	    AmiClip/Catalogs/README.txt:catalogs/README.txt \
	    AmiClip/support/gencat.py:support/gencat.py

# Both files for Aminet. The version comes from version.h.
aminet: all
	@mkdir -p out/aminet
	@$(MAKE) --no-print-directory lha LHA=out/aminet/AmiClip.lha
	@v=$$(sed -n 's/^#define AMICLIP_VERNUM *"\(.*\)".*/\1/p' src/version.h); \
	  test -n "$$v" && sed "s/@VERSION@/$$v/" support/aminet/AmiClip.readme >out/aminet/AmiClip.readme

.PHONY: lha aminet

$(program).info: support/icon.png support/icon_sel.png support/icon_old.png support/make_icon.py
	$(info Generating $@)
	@python3 support/make_icon.py $@ --tooltypes DONOTWAIT CX_POPUP=YES CX_PRIORITY=0

ifeq ($(NEED_ELF2HUNK),1)

$(program): $(program).elf
	$(info Elf2Hunk $@)
	@$(ELF2HUNK) $(program).elf $(program)
	@cp $(program) $(program).exe

$(program).elf: $(objects)
	$(info Linking $@)
	@$(CC) $(CCFLAGS) $(LDFLAGS) $(objects) -o $@
	@$(OBJDUMP) --disassemble --no-show-raw-ins \
	    --visualize-jumps -S $@ >$(program).s

else

$(program): $(objects)
	$(info Linking $@)
	@$(CC) $(CCFLAGS) $(LDFLAGS) $(objects) -o $@
	@$(OBJDUMP) --disassemble --no-show-raw-ins \
	    --visualize-jumps -S $@ >$(program).s
	$(info Stripping $@)
	@$(STRIP) $@

endif

clean:
	$(info Cleaning...)
	@find obj out -mindepth 1 -maxdepth 1 -type f -delete 2>/dev/null || true
	@rm -f $(STRINGS_H)

-include $(src_obj:.o=.d)
ifeq ($(TOOLCHAIN),bartman)
-include obj/gcc8_c_support.d obj/gcc8_a_support.d
endif

$(src_obj) : obj/%.o : src/%.c
	$(info Compiling $<)
	@$(CC) $(CCFLAGS) -c -o $@ $<

obj/gcc8_c_support.o : support/gcc8_c_support.c
	$(info Compiling $<)
	@$(CC) $(CCFLAGS) -c -o $@ $<

obj/gcc8_a_support.o : support/gcc8_a_support.s
	$(info Assembling $<)
	@$(AS) $(ASFLAGS) --MD obj/gcc8_a_support.d -o $@ $<
