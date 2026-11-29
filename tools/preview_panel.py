import re, sys
from PIL import Image, ImageDraw, ImageFont

W, H = 760, 690
S = 3

hdr = open("src/ascii_font_data.h").read()
adv = [float(v) for v in re.search(r"kAsciiAdvance\[98\] = \{(.*?)\};", hdr, re.S).group(1).replace("f", "").replace("\n", " ").split(",") if v.strip()]

atlas = Image.open("data/ascii.png").convert("RGBA")
table = Image.open("data/table.png").convert("RGBA")
assert table.size == (W*S, H*S), table.size

MUTED = (120, 140, 160, 255)

def tint(glyph, color):
    out = Image.new("RGBA", glyph.size, color)
    out.putalpha(glyph.getchannel("A"))
    return out

def text(base, x, cy, size, s, color=(255,255,255,255)):
    scale = size / 72.0
    pad = 12 * scale
    cell = 96 * scale
    top = cy - size / 2.0
    pen = x
    for ch in s:
        if ch == "\u00b0": idx = 95
        elif ch == "\u00b7": idx = 96
        elif ch == "\u2013": idx = 97
        elif 32 <= ord(ch) < 127: idx = ord(ch) - 32
        else:
            pen += size * 0.45
            continue
        cx, cyy = idx % 10, idx // 10
        g = atlas.crop((cx*96, cyy*96, (cx+1)*96, (cyy+1)*96))
        tw = max(1, round(cell*S))
        g = g.resize((tw, tw), Image.LANCZOS)
        base.alpha_composite(tint(g, color), (round((pen-pad)*S), round((top-pad)*S)))
        pen += adv[idx] * size

def rect(base, x, ytop, w, h, rgba):
    ov = Image.new("RGBA", base.size, (0,0,0,0))
    ImageDraw.Draw(ov).rectangle([round(x*S), round(ytop*S), round((x+w)*S)-1, round((ytop+h)*S)-1], fill=rgba)
    base.alpha_composite(ov)

AMBER = (255, 200, 87, 255)

def render(path, hdg, trk, alt_ft, sel_ft, fir, auto, dir_, warning=None):
    base = table.copy()
    colx = [20, 388][dir_]
    for i, sym in enumerate(("-", "+")):
        cx = 690 + i * 24
        rect(base, cx-10, 8, 20, 20, (53,195,232,41))
        rect(base, cx-10, 8, 20, 1, (53,195,232,140))
        idx = ord(sym) - 32
        text(base, cx - adv[idx]*15/2.0, 18, 15, sym, (217,237,255,255))
    rect(base, colx+1, 92+1, 352-2, 38-2, (53,195,232,61))
    rect(base, colx+1, 92+1, 352-2, 2, (53,195,232,242))
    rect(base, colx+1, 92+38-2, 352-2, 1, (53,195,232,140))
    lv = [14900,13700,12500,11900,11300,10700,10100,9500,8900,8100,7500,6900,6300,5700,5100,4500,3900,3300,2700,2100,1500,900] if dir_ == 0 else [15500,14300,13100,12200,11600,11000,10400,9800,9200,8400,7800,7200,6600,6000,5400,4800,4200,3600,3000,2400,1800,1200,600]
    m = alt_ft * 0.3048
    best_i, best = 0, 1e9
    for i, v in enumerate(lv):
        d = abs(v-m)
        if d < best: best_i, best = i, d
    if best <= 150:
        y = 132 + best_i*22 + 1
        rect(base, colx+1, y, 352-2, 22-1, (53,195,232,56))
        rect(base, colx-6, y, 4, 22-1, (49,165,196,255))
        rect(base, colx+1, y, 352-2, 1, (53,195,232,179))

    if sel_ft:
        sel_m = sel_ft * 0.3048
        sel_i, sel_best = 0, 1e9
        for i, v in enumerate(lv):
            dd = abs(v-sel_m)
            if dd < sel_best: sel_i, sel_best = i, dd
        if sel_best <= 150:
            y = 132 + sel_i*22
            rect(base, colx+1, y, 352-2, 1, (255,200,87,230))
            rect(base, colx+1, y+22-1, 352-2, 1, (255,200,87,150))
            rect(base, colx+352-3, y, 2, 22, (255,200,87,210))

    hdg_color = (53,195,232,255) if best <= 150 else (255,255,255,255)
    text(base, 82, 74, 12.5, "%03d\u00b0" % (round(hdg) % 360), hdg_color)
    text(base, 192, 74, 12.5, "%03d\u00b0" % (round(trk) % 360), (53,195,232,255))
    text(base, 300, 74, 12.5, "%d m / %d ft" % (round(alt_ft*0.3048/10)*10, round(alt_ft/10)*10))
    text(base, 448, 74, 8.5, "[STD]", (120,140,160,255))
    text(base, 532, 74, 11.5, "000\u00b0-179\u00b0" if dir_ == 0 else "180\u00b0-359\u00b0", (230,242,255,255))
    if warning:
        text(base, 300, 18, 9.0, warning, AMBER)
    if sel_ft:
        text(base, 400, 660, 9.0, "SEL %d ft" % (round(sel_ft/10)*10), AMBER)
    foot = "FIR %s \u00b7 %s" % (fir, "AUTO" if auto else "MANUAL")
    width = sum((adv[95] if ch == "\u00b0" else adv[96] if ch == "\u00b7" else adv[ord(ch)-32]) * 9.5 for ch in foot)
    text(base, 740-width, 660, 9.5, foot, MUTED)
    base.save(path)
    print("wrote", path)

render("../research/panel_preview_west.png", 256, 251, 35100, 34100, "ZBPE", True, 1,
       warning="! NOT WEST 10698m UP11000+302 DN10400-298")
render("../research/panel_preview_east.png", 92, 88, 10700, 10700, "ZSHA", True, 0)
render("docs/preview.png", 92, 88, 10700, 10700, "ZSHA", True, 0)

settings = Image.open("data/settings.png").convert("RGBA")
base = table.copy()
base.alpha_composite(settings)
def ctext(base, cx, cy, size, s, color=(255,255,255,255)):
    w = sum(adv[ord(c)-32] for c in s) * size
    text(base, cx - w/2.0, cy, size, s, color)
ctext(base, 380, 268, 24, "8900 m")
ctext(base, 380, 348, 12, "3000 m")
ctext(base, 380, 405, 12, "3600 m")
text(base, 300, 438, 11, "[x]", (53,195,232,255))
ctext(base, 380, 488, 13, "ZSSS")
ctext(base, 380, 516, 8.5, "TA 9850  TL 11800 FT", (53,195,232,255))
ctext(base, 380, 540, 13, "ZPPP")
ctext(base, 380, 568, 8.5, "TA 17720  TL 19700 FT", (53,195,232,255))
base.save("docs/settings_preview.png")
print("wrote docs/settings_preview.png")
