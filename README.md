# AmiClip

Copy text from **any** window on the Amiga, also from windows that have no copy
function: requesters, About windows, old programs, Workbench itself. And paste it
into any program you can type in.

https://github.com/ChuckyGang/AmiClip

Download: [latest build](https://github.com/ChuckyGang/AmiClip/releases/tag/proto) (LHA, program and icon)

## Using it

AmiClip is a commodity: it runs in the background.

| | |
|---|---|
| **Copy text** | hold **Ctrl** and drag a frame around the text with the left mouse button. It need not cover the lines completely: what was read lights up for a moment |
| **Copy a word** | **Ctrl**-click it; the word lights up for a moment |
| **Copy a whole text field** | **Ctrl**-click the field; you also get the part that does not fit in it |
| **Paste** | **Ctrl Shift V** or a **Ctrl**-click with the **right** mouse button types the clipboard into the active window. The same again stops it |
| **Save a picture** | hold **Ctrl Shift** and drag a frame. The part of the screen is saved as an IFF ILBM file |
| **Save a whole window** | **Ctrl Shift**-click it; on the bare screen you get the whole screen |
| **Save the whole screen** | **Ctrl Shift S**: the front screen, also when it has no free place to click |
| **Settings** | **Ctrl Shift C**, or start AmiClip again, or use Exchange |

The pointer can be anywhere for a paste with the mouse: the text goes to the active
window, not to the one under it.

**Esc** or another mouse button cancels a frame. The screen flashes when no text was
found; the clipboard is left alone then.

It uses the normal clipboard (unit 0, FTXT): what you copy can be pasted with the
Shell's or an editor's own paste, and AmiClip can paste what they copied.

## Settings

Which keys to hold and which mouse button to use, for text, for pictures and for
paste. Set the button for paste to **Off** if you do not want one. The
drawer for pictures, and whether to ask for a file name. The paste, window and
screenshot keys are written the way Commodities want it, like `control shift v` or
`lcommand f5`; leave one empty to have none. **Speed**: choose a slower one when a
program loses characters, for example a terminal.

In Amiberry, keys with both Ctrl and Alt do not reach the Amiga unless you turn off
*Ctrl+Alt releases capture* on its Miscellaneous page. A Linux desktop may also keep
Alt with a mouse button for itself.

**Save** keeps the settings, **Use** is until the next reset, **Quit** ends AmiClip.

## Starting it with the system

Put the icon in WBStartup and set the tooltype `CX_POPUP=NO`, so that the window does
not open. Or in S:User-Startup:

    Run >NIL: AmiClip CX_POPUP=NO

`CX_PRIORITY` is known as well.

## What it can read

AmiClip compares the pixels with the fonts in memory. That is exact, not a guess: it
works with every bitmap font from 5 to 64 pixels high, proportional ones too, and
with bold and underlined text. Several lines keep their indentation and columns.

It cannot read

* text that is not visible (except in a text field)
* anti-aliased text, italic made by the system, and colour fonts
* text with a pattern over it, like a disabled gadget
* text in a program's own font that is not in memory as an Amiga font

In some fonts two characters are the same picture, like I and l. AmiClip then
chooses by the letters next to it, which can be wrong.

A 68000 at 7 MHz needs a second or two for a line, about 20 seconds for a window full
of text, and a minute or more for a window full of gadgets.

## Requirements

AmigaOS 2.04 or later; tested with 2.1, 3.1 and 3.2. Graphics cards: any screen depth,
with Picasso96 or CyberGraphX (`cybergraphics.library`, which Picasso96 has too).

Hi- and truecolour screens are saved as 24-bit ILBM; to look at these you need a
picture datatype that knows them.

## Translations

See `catalogs/README.txt`.

## Building

`make` (Bartman's m68k-amiga-elf-gcc from the VS Code extension, or Bebbo's gcc with
`TOOLCHAIN=bebbo`). `make test` builds `out/cliptest`, which tests AmiClip on the
Amiga by moving the mouse and pressing keys: copy `test/AmiClip.prefs` to ENV:, assign
T9: to a drawer for the pictures, start AmiClip, then cliptest.

## Credits

John Hertell (direction), Claude Code (programming). MIT licence, see LICENSE.
