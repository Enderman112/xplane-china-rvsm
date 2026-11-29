
import json, os, math
from PIL import Image, ImageDraw, ImageFont

S = 3  # supersample: the panel is downscaled on the fly, so keep extra detail
W, H = 760, 690
BG      = (14, 22, 33, 255)
BAR     = (19, 30, 44, 255)
PANEL   = (16, 26, 39, 255)
STRIPE  = (20, 32, 47, 255)
BORDER  = (42, 62, 84, 255)
TEXT    = (232, 240, 247, 255)
MUTED   = (143, 163, 184, 255)
ACCENT  = (53, 195, 232, 255)
AMBER   = (255, 200, 87, 255)
GREEN   = (126, 217, 168, 255)

FONT_CJK = "/System/Library/Fonts/Hiragino Sans GB.ttc"
def cjk(size, bold=False):
    return ImageFont.truetype(FONT_CJK, int(size*S), index=1 if bold else 0)
def cjk_plain(size):
    return ImageFont.truetype(FONT_CJK, int(size*S), index=0)

def px(v): return int(round(v*S))

Wp, Hp = px(W), px(H)
img = Image.new("RGBA", (Wp, Hp), BG)
d = ImageDraw.Draw(img)

# window border
d.rounded_rectangle([0, 0, Wp-1, Hp-1], radius=px(10), outline=BORDER, width=px(1.2))

# title bar
d.rounded_rectangle([0, 0, Wp-1, px(36)], radius=px(10), fill=BAR)
d.rectangle([0, px(26), Wp-1, px(36)], fill=BAR)
d.line([0, px(36), Wp-1, px(36)], fill=BORDER, width=px(1))

f_title = cjk(16, True)
d.text((px(20), px(18)), "中国 RVSM 飞行高度层配备表", font=f_title, fill=TEXT, anchor="lm")

# close glyph
cx, cy, r = px(W-25), px(18), px(11)
d.ellipse([cx-r, cy-r, cx+r, cy+r], outline=(90, 112, 136, 255), width=px(1))
lw = px(1.6)
d.line([cx-px(4.5), cy-px(4.5), cx+px(4.5), cy+px(4.5)], fill=(196, 210, 224, 255), width=lw)
d.line([cx-px(4.5), cy+px(4.5), cx+px(4.5), cy-px(4.5)], fill=(196, 210, 224, 255), width=lw)

# settings (gear) glyph left of the zoom buttons
gx, gy = px(W-94), px(18)
d.ellipse([gx-px(7), gy-px(7), gx+px(7), gy+px(7)],
          outline=(120, 140, 160, 255), width=px(1.2))
d.ellipse([gx-px(2.5), gy-px(2.5), gx+px(2.5), gy+px(2.5)],
          fill=(120, 140, 160, 255))
for k in range(8):
    a = k * math.pi / 4.0
    d.line([gx+math.cos(a)*px(7), gy+math.sin(a)*px(7),
            gx+math.cos(a)*px(9.5), gy+math.sin(a)*px(9.5)],
           fill=(120, 140, 160, 255), width=px(1.2))

# subtitle
f_sub = cjk(10)
d.text((px(20), px(45)), "中国空域 · 米制 RVSM 高度层配备（8900–12500 m）｜依据 CAAC AC-91-FS-2017-007R1 附件 3", font=f_sub, fill=MUTED, anchor="lm")
# status line
f_lab = cjk(11)
f_lab_b = cjk(11, True)
d.text((px(20), px(74)), "真航向", font=f_lab, fill=MUTED, anchor="lm")
d.text((px(130), px(74)), "真航迹", font=f_lab, fill=MUTED, anchor="lm")
d.text((px(240), px(74)), "气压高度", font=f_lab, fill=MUTED, anchor="lm")
d.text((px(490), px(74)), "适用", font=f_lab, fill=MUTED, anchor="lm")

# table column headers
COL_X = [20, 388]
COL_W = 352
HEADER_TOP, HEADER_H = 92, 38
TABLE_TOP, ROW_H = 132, 22
for i, x in enumerate(COL_X):
    hx0, hx1 = px(x), px(x+COL_W)
    d.rounded_rectangle([hx0, px(HEADER_TOP), hx1, px(HEADER_TOP+HEADER_H)], radius=px(6), fill=PANEL, outline=BORDER, width=px(1))
    label = "航线角 000°–179°" if i == 0 else "航线角 180°–359°"
    d.text((px(x+COL_W/2), px(HEADER_TOP+13)), label, font=cjk(12.5, True), fill=TEXT, anchor="mm")
    d.text((px(x+92), px(HEADER_TOP+29)), "米", font=f_lab, fill=MUTED, anchor="mm")
    d.text((px(x+260), px(HEADER_TOP+29)), "英尺", font=f_lab, fill=MUTED, anchor="mm")

levels = json.load(open("tools/levels.json"))
east, west = levels["east"], levels["west"]
f_num = cjk(12.5, True)
f_row_e = cjk(12.5, True)
for i in range(max(len(east), len(west))):
    y0 = px(TABLE_TOP + i*ROW_H)
    y1 = px(TABLE_TOP + (i+1)*ROW_H)
    if i % 2 == 1:
        d.rectangle([px(20), y0, px(740), y1], fill=STRIPE)
    d.line([px(20), y1, px(740), y1], fill=(28, 43, 60, 255), width=px(0.6))
    if i < len(east):
        m, ft = east[i]
        d.text((px(COL_X[0]+92), px(TABLE_TOP + i*ROW_H + ROW_H/2)), str(m), font=f_num, fill=TEXT, anchor="mm")
        d.text((px(COL_X[0]+260), px(TABLE_TOP + i*ROW_H + ROW_H/2)), str(ft), font=f_num, fill=(210, 224, 238, 255), anchor="mm")
    if i < len(west):
        m, ft = west[i]
        d.text((px(COL_X[1]+92), px(TABLE_TOP + i*ROW_H + ROW_H/2)), str(m), font=f_num, fill=TEXT, anchor="mm")
        d.text((px(COL_X[1]+260), px(TABLE_TOP + i*ROW_H + ROW_H/2)), str(ft), font=f_num, fill=(210, 224, 238, 255), anchor="mm")

# vertical divider between m/ft
for x in COL_X:
    d.line([px(x+180), px(TABLE_TOP), px(x+180), px(TABLE_TOP+23*ROW_H)], fill=(30, 46, 64, 255), width=px(0.8))

# footer
FY = TABLE_TOP + 23*ROW_H + 16
d.line([px(20), px(FY-8), px(740), px(FY-8)], fill=BORDER, width=px(1))
d.text((px(20), px(FY+4)), "管制员以米制发布高度层指令，机组按本表换算英制高度层飞行 · 仅供模拟飞行参考", font=cjk(9), fill=(132, 152, 172, 255), anchor="lm")

img.save("data/table.png")
print("table.png", img.size)

# ---------------- settings overlay ----------------
si = Image.new("RGBA", (Wp, Hp), (0, 0, 0, 0))
sd = ImageDraw.Draw(si)
sd.rectangle([0, px(36), Wp, Hp], fill=(4, 8, 14, 170))
sd.rounded_rectangle([px(150), px(150), px(610), px(670)], radius=px(12),
                     fill=(18, 28, 42, 255), outline=(60, 84, 108, 255),
                     width=px(1.2))
sd.text((px(380), px(185)), "高度表与自动弹出设置", font=cjk(15, True),
        fill=TEXT, anchor="mm")
sd.text((px(380), px(222)), "自动弹出高度阈值", font=cjk(11), fill=MUTED,
        anchor="mm")

# auto-popup threshold minus / plus
for bx, sign in ((250, -1), (510, 1)):
    sd.ellipse([px(bx-22), px(268-22), px(bx+22), px(268+22)],
               fill=(22, 36, 52, 255), outline=(60, 84, 108, 255),
               width=px(1.2))
    sd.line([px(bx-9), px(268), px(bx+9), px(268)],
            fill=(210, 224, 238, 255), width=px(2))
    if sign > 0:
        sd.line([px(bx), px(268-9), px(bx), px(268+9)],
                fill=(210, 224, 238, 255), width=px(2))

sd.line([px(180), px(300), px(580), px(300)], fill=BORDER, width=px(1))
sd.text((px(380), px(318)), "过渡高度 TA (m)", font=cjk(11), fill=MUTED,
        anchor="mm")
sd.text((px(380), px(375)), "过渡高度层 TL (m)", font=cjk(11), fill=MUTED,
        anchor="mm")

for cy in (348, 405):
    for bx, sign in ((300, -1), (460, 1)):
        sd.ellipse([px(bx-14), px(cy-14), px(bx+14), px(cy+14)],
                   fill=(22, 36, 52, 255), outline=(60, 84, 108, 255),
                   width=px(1.2))
        sd.line([px(bx-7), px(cy), px(bx+7), px(cy)],
                fill=(210, 224, 238, 255), width=px(1.8))
        if sign > 0:
            sd.line([px(bx), px(cy-7), px(bx), px(cy+7)],
                    fill=(210, 224, 238, 255), width=px(1.8))

# checkbox labels (the boxes themselves are drawn live)
sd.text((px(320), px(438)), "自动切换 QNH/STD", font=cjk(10), fill=TEXT,
        anchor="lm")
sd.text((px(380), px(458)), "0 = 任意高度/关闭 · 步长 300 m", font=cjk(9),
        fill=(120, 140, 160, 255), anchor="mm")

sd.text((px(180), px(488)), "起飞机场 ICAO", font=cjk(9),
        fill=MUTED, anchor="lm")
sd.rounded_rectangle([px(300), px(474), px(460), px(502)], radius=px(6),
                     fill=(14, 24, 36, 255), outline=(60, 84, 108, 255),
                     width=px(1.2))
sd.text((px(180), px(540)), "降落机场 ICAO", font=cjk(9),
        fill=MUTED, anchor="lm")
sd.rounded_rectangle([px(300), px(526), px(460), px(554)], radius=px(6),
                     fill=(14, 24, 36, 255), outline=(60, 84, 108, 255),
                     width=px(1.2))

sd.rounded_rectangle([px(300), px(592), px(460), px(636)], radius=px(8),
                     fill=(24, 40, 58, 255), outline=ACCENT, width=px(1.2))
sd.text((px(380), px(614)), "完成", font=cjk(12.5, True), fill=TEXT,
         anchor="mm")

# close button of the settings card
ccx, ccy, ccr = px(586), px(185), px(13)
sd.ellipse([ccx-ccr, ccy-ccr, ccx+ccr, ccy+ccr],
           outline=(90, 112, 136, 255), width=px(1))
sd.line([ccx-px(4.5), ccy-px(4.5), ccx+px(4.5), ccy+px(4.5)],
        fill=(196, 210, 224, 255), width=px(1.4))
sd.line([ccx-px(4.5), ccy+px(4.5), ccx+px(4.5), ccy-px(4.5)],
        fill=(196, 210, 224, 255), width=px(1.4))

si.save("data/settings.png")
print("settings.png", si.size)

# ---------------- ASCII atlas ----------------
FONT_ASCII = "/System/Library/Fonts/Hiragino Sans GB.ttc"
PIX = 72          # em pixels
PAD = 12
CELL = PIX + PAD*2
chars = [chr(c) for c in range(32, 127)] + ["°", "·", "–"]
# dedupe preserving order
seen=set(); chars=[c for c in chars if not (c in seen or seen.add(c))]
cols = 10
rows = (len(chars)+cols-1)//cols
AW, AH = cols*CELL, rows*CELL
atlas = Image.new("RGBA", (AW, AH), (255,255,255,0))
ad = ImageDraw.Draw(atlas)
f = ImageFont.truetype(FONT_ASCII, PIX, index=1)
ascent, descent = f.getmetrics()
adv = {}
for idx, ch in enumerate(chars):
    cx, cy = (idx % cols)*CELL, (idx // cols)*CELL
    ad.text((cx+PAD, cy+PAD+ascent), ch, font=f, fill=(255,255,255,255), anchor="ls")
    adv[ch] = f.getlength(ch) / PIX
atlas.save("data/ascii.png")
print("ascii.png", atlas.size, "chars", len(chars), "ascent", ascent)

# C++ header
lines = []
lines.append("// Generated by tools/gen_assets.py -- do not edit.")
lines.append("#pragma once")
lines.append("static const int kUiW = %d;" % W)
lines.append("static const int kUiH = %d;" % H)
lines.append("static const int kTitleBarH = 36;")
lines.append("static const int kTableTop = %d;" % TABLE_TOP)
lines.append("static const int kRowH = %d;" % ROW_H)
lines.append("static const int kHeaderTop = %d;" % HEADER_TOP)
lines.append("static const int kHeaderH = %d;" % HEADER_H)
lines.append("static const int kColX[2] = {%d, %d};" % tuple(COL_X))
lines.append("static const int kColW = %d;" % COL_W)
lines.append("static const int kAsciiCell = %d;" % CELL)
lines.append("static const int kAsciiGrid = %d;" % cols)
lines.append("static const int kAsciiPix = %d;" % PIX)
lines.append("static const int kAsciiPad = %d;" % PAD)
lines.append("static const int kAsciiW = %d;" % AW)
lines.append("static const int kAsciiH = %d;" % AH)
lines.append("static const int kAsciiAscent = %d;" % ascent)
lines.append("static const float kAsciiAdvance[%d] = {" % len(chars))
for i in range(0, len(chars), 8):
    chunk = chars[i:i+8]
    lines.append("  " + ", ".join("%.6ff" % adv[c] for c in chunk) + ",")
lines.append("};")
# map 256 entries -> index or -1
mp = [-1]*256
for idx, ch in enumerate(chars):
    o = ord(ch)
    if o < 256: mp[o] = idx
lines.append("static const short kAsciiMap[256] = {")
for i in range(0, 256, 16):
    lines.append("  " + ", ".join(str(v) for v in mp[i:i+16]) + ",")
lines.append("};")
open("src/ascii_font_data.h", "w").write("\n".join(lines) + "\n")

# rvsm table header
l2 = []
l2.append("// Generated by tools/gen_assets.py -- do not edit.")
l2.append("#pragma once")
l2.append("struct RvsmLevel { int meters; int feet; };")
for key, name in (("east","kEastLevels"),("west","kWestLevels")):
    arr = levels[key]
    l2.append("static const RvsmLevel %s[%d] = {" % (name, len(arr)))
    for m, ft in arr:
        l2.append("  {%d, %d}," % (m, ft))
    l2.append("};")
l2.append("static const int kEastCount = %d;" % len(levels["east"]))
l2.append("static const int kWestCount = %d;" % len(levels["west"]))
open("src/rvsm_table_data.h", "w").write("\n".join(l2) + "\n")
print("headers written")
