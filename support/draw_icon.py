#!/usr/bin/env python3
"""Draws the icon pictures: a clipboard with marked text (icon*.png)."""
import os
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))

def glow(sel):
    k = 8; im = Image.new('RGBA', (46 * k, 46 * k)); d = ImageDraw.Draw(im)
    R = lambda a, b, c, e, r, f, o=(40, 40, 50, 255): d.rounded_rectangle((a * k, b * k, c * k, e * k), r * k, f, o, k)
    if sel: d.rounded_rectangle((3 * k, 2 * k, 43 * k, 45 * k), 6 * k, (255, 221, 90, 255))
    R(6, 6, 38, 43, 3, (176, 118, 62, 255))
    R(10, 11, 34, 40, 1, (250, 250, 246, 255))
    R(15, 3, 29, 12, 2, (190, 196, 208, 255)); R(20, 1, 24, 6, 2, (222, 226, 234, 255))
    for i, w in enumerate((19, 14, 18, 11, 16)):
        y = 16 + i * 5
        if i in (1, 2): d.rectangle((12 * k, (y - 1.4) * k, (13.5 + w) * k, (y + 3.2) * k), fill=(70, 130, 220, 255))
        d.rectangle((13 * k, y * k, (12 + w) * k, (y + 1.8) * k), fill=(255, 255, 255, 255) if i in (1, 2) else (90, 94, 108, 255))
    d.polygon([(int(a * k), int(b * k)) for a, b in ((30, 24), (30, 38.5), (33.4, 35.3), (36, 41), (39, 39.7), (36.4, 34.2), (41, 34))], fill=(220, 50, 40, 255), outline=(60, 10, 10, 255))
    im = im.resize((46, 46), Image.LANCZOS)
    im.putalpha(im.getchannel('A').point(lambda v: 255 if v > 127 else 0))
    return im

def old():
    im = Image.new('RGBA', (48, 24), (170, 170, 170, 255)); d = ImageDraw.Draw(im)
    b, w, u = (0, 0, 0, 255), (255, 255, 255, 255), (102, 136, 187, 255)
    d.rectangle((6, 3, 40, 22), fill=u, outline=b); d.rectangle((10, 6, 36, 20), fill=w, outline=b)
    d.rectangle((16, 1, 30, 6), fill=(170, 170, 170, 255), outline=b)
    for i, n in enumerate((18, 14, 18, 12)):
        y = 9 + i * 3
        if i in (1, 2): d.rectangle((12, y - 1, 13 + n, y + 1), fill=u)
        d.line((13, y, 12 + n, y), fill=b)
    return im

glow(False).save(HERE + '/icon.png'); glow(True).save(HERE + '/icon_sel.png'); old().save(HERE + '/icon_old.png')
