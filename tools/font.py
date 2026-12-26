"""Pack the UI glyphs at 4 bits per pixel. Run at repo root with Pillow.

Optional argument: path to DejaVuSans-Bold.ttf when it is not installed.
"""
import math
import sys
from pathlib import Path
from struct import pack
from PIL import Image, ImageDraw, ImageFont

face = sys.argv[1] if len(sys.argv) > 1 else "DejaVuSans-Bold.ttf"

chars = set("".join(chr(i) for i in range(32, 127)))
chars.update(c for c in Path("main/ui.cpp").read_text(encoding="utf-8") if ord(c)>127)
# Every Vietnamese letter, so Xiaozhi transcripts and answers render.
vowels = "aăâeêioôơuưy"
marks = "\u0300\u0301\u0309\u0303\u0323"
import unicodedata
for v in vowels + vowels.upper():
    chars.add(v)
    chars.update(unicodedata.normalize("NFC", v + m) for m in marks)
chars.update("đĐ“”‘’–—…«»°·")
out = bytearray()
def pack_glyph(code, size, advance, image):
    raw = image.tobytes()
    out.extend(pack("<HBBBB", code, size, advance, *image.size))
    out.extend((a&240)+(b>>4) for a,b in zip(raw[::2],raw[1::2]))
chars.update(c for c in Path("main/stations.h").read_text(encoding="utf-8") if ord(c)>127)
chars = {c for c in chars if not 0xE000 <= ord(c) < 0xE100}  # icons, drawn below
for size, alphabet in [(13, sorted(chars)), (18, sorted(chars)), (26, "0123456789:.,-−+×÷%()= °"),
                       (76, "0123456789:-°"), (130, "0123456789:-")]:
    font = ImageFont.truetype(face,size)
    for c in sorted(alphabet):
        w = round(font.getlength(c))
        width = (w+3)&~1
        h = size + 8
        image = Image.new("L", (width,h))
        ImageDraw.Draw(image).text((1,size+1),c,font=font,anchor="ls",fill=255)
        pack_glyph(ord(c), size, w, image)

# Icons: white shapes on a 24 x 24 grid, drawn large and scaled down. They are
# original drawings, stored as private-use characters from U+E000 in the order
# of `Icon` in main/ui.cpp.
Q = 16
class Pen:
    def __init__(self):
        self.image = Image.new("L", (24*Q, 24*Q))
        self.d = ImageDraw.Draw(self.image)
    def _p(self, pts): return [(x*Q, y*Q) for x, y in pts]
    def dot(self, x, y, r, fill=255):
        self.d.ellipse([(x-r)*Q, (y-r)*Q, (x+r)*Q, (y+r)*Q], fill=fill)
    def ring(self, x, y, r, w=2, a=0, b=360):
        self.d.arc([(x-r-w/2)*Q, (y-r-w/2)*Q, (x+r+w/2)*Q, (y+r+w/2)*Q], a, b, fill=255, width=round(w*Q))
        if b - a < 360:
            for t in (a, b):
                self.dot(x + r*math.cos(math.radians(t)), y + r*math.sin(math.radians(t)), w/2)
    def line(self, *pts, w=2, fill=255):
        self.d.line(self._p(pts), fill=fill, width=round(w*Q), joint="curve")
        for x, y in pts: self.dot(x, y, w/2, fill)
    def box(self, x, y, w, h, r=2, fill=255, line=0):
        k = dict(outline=255, width=round(line*Q)) if line else dict(fill=fill)
        self.d.rounded_rectangle([x*Q, y*Q, (x+w)*Q, (y+h)*Q], r*Q, **k)
    def poly(self, *pts, fill=255): self.d.polygon(self._p(pts), fill=fill)

def assistant(p):
    p.box(9, 3, 6, 11, 3); p.ring(12, 10.5, 6, 2, 0, 180); p.line((12, 17), (12, 20.5)); p.line((8.5, 21), (15.5, 21))
def alarm(p):
    p.ring(12, 13, 7); p.line((12, 9), (12, 13), (15, 15)); p.line((3.5, 7), (7, 3.8)); p.line((20.5, 7), (17, 3.8))
def radio(p):
    p.dot(12, 12, 2.4); p.line((12, 13), (12, 21))
    for r in (5.5, 9.5): p.ring(12, 12, r, 2, -48, 48); p.ring(12, 12, r, 2, 132, 228)
def gear(p):
    for k in range(8):
        a = math.radians(k*45+22.5); p.line((12+6*math.cos(a), 12+6*math.sin(a)), (12+8.6*math.cos(a), 12+8.6*math.sin(a)), w=3.4)
    p.dot(12, 12, 7.6); p.dot(12, 12, 3.1, 0)
def timer(p):
    p.ring(12, 13.5, 7); p.line((9.5, 3), (14.5, 3)); p.line((12, 3), (12, 6)); p.line((12, 13.5), (15, 10)); p.line((18.5, 6), (19.5, 7))
def calendar(p):
    p.box(3.5, 5, 17, 15.5, 3, line=2); p.box(3.5, 5, 17, 5.5, 2.5); p.line((8, 3), (8, 6)); p.line((16, 3), (16, 6))
    for x in (8, 12, 16):
        for y in (13.5, 17): p.dot(x, y, 1.1)
def merge(p):
    p.box(3, 3, 11, 11, 2.5, line=2); p.box(9, 9, 13, 13, 3, 0); p.box(10, 10, 11, 11, 2.5)
    p.line((15.5, 13), (15.5, 18), fill=0, w=1.8); p.line((13, 15.5), (18, 15.5), fill=0, w=1.8)
def wifi(p):
    p.dot(12, 18.5, 2)
    for r in (5.5, 9.5, 13.5): p.ring(12, 18.5, r, 2.2, 225, 315)
def moon(p):
    p.dot(11.5, 12.5, 8.5); p.dot(15.5, 9, 7.3, 0)
    p.line((17, 4.5), (17, 7.5), w=1.4); p.line((15.5, 6), (18.5, 6), w=1.4)
def update(p):
    p.line((12, 3.5), (12, 14.5), w=2.4); p.line((7.5, 10.5), (12, 15), (16.5, 10.5), w=2.4); p.line((4, 16), (4, 20), (20, 20), (20, 16))
def info(p):
    p.ring(12, 12, 8.5); p.dot(12, 7.8, 1.5); p.line((12, 11.5), (12, 16.5), w=2.4)
def sun(p):
    p.dot(12, 12, 4.4)
    for k in range(8):
        a = math.radians(k*45); p.line((12+7.4*math.cos(a), 12+7.4*math.sin(a)), (12+9.6*math.cos(a), 12+9.6*math.sin(a)))
def volume(p):
    p.poly((3, 9), (7, 9), (12, 4.5), (12, 19.5), (7, 15), (3, 15)); p.ring(12, 12, 4.2, 2, -45, 45); p.ring(12, 12, 8, 2, -45, 45)
def turn(p):
    p.box(8, 4.5, 8, 15, 2, line=2); p.ring(12, 12, 10, 1.8, 195, 250); p.ring(12, 12, 10, 1.8, 15, 70)
    p.poly((6.4, 1.2), (11.4, 1.9), (7.8, 5.6)); p.poly((17.6, 22.8), (12.6, 22.1), (16.2, 18.4))
def theme(p):
    p.ring(12, 12, 8.5); p.d.pieslice([3.5*Q, 3.5*Q, 20.5*Q, 20.5*Q], -90, 90, fill=255)
def play(p): p.poly((7.5, 4.5), (19.5, 12), (7.5, 19.5)); p.line((8, 5.3), (18.8, 12), (8, 18.7), (8, 5.3), w=1.6)
def stop(p): p.box(5.5, 5.5, 13, 13, 2.5)
def back(p): p.line((14.5, 5), (8, 12), (14.5, 19), w=2.8)
def forward(p): p.line((9.5, 5), (16, 12), (9.5, 19), w=2.8)
def screen(p): p.box(3, 4.5, 18, 12.5, 2.5, line=2); p.line((8.5, 20.5), (15.5, 20.5))
def cloud_(p, x=0, y=0):
    p.dot(7.5+x, 14+y, 4); p.dot(12.5+x, 11+y, 5.2); p.dot(17+x, 14.5+y, 3.5); p.box(6+x, 13+y, 12.5, 5, 2.4)
def cloud(p): cloud_(p)
def partly(p):
    p.dot(16.5, 7.5, 3.4)
    for k in range(8):
        a = math.radians(k*45); p.line((16.5+5.4*math.cos(a), 7.5+5.4*math.sin(a)), (16.5+6.6*math.cos(a), 7.5+6.6*math.sin(a)), w=1.5)
    p.dot(7, 16, 5.1, 0); p.dot(12, 13, 6.3, 0); p.dot(16, 16.5, 4.6, 0); cloud_(p, -1, 2)
def fog(p):
    p.line((6, 7), (18, 7)); p.line((3.5, 11), (16, 11)); p.line((8, 15), (20.5, 15)); p.line((5.5, 19), (17, 19))
def rain(p):
    cloud_(p, 0, -3.5)
    for x in (8, 12.3, 16.6): p.line((x, 17.5), (x-1.3, 21), w=1.8)
def storm(p):
    cloud_(p, 0, -3.5); p.poly((12.6, 15.5), (8.6, 20), (11.4, 20), (10.4, 23.6), (15, 18.6), (12.2, 18.6), (14, 15.5))
def money(p):
    p.ring(12, 12, 8.8); p.line((14.8, 8.8), (12, 7.8), (9.3, 9), (9.6, 11), (14.4, 13), (14.7, 15), (12, 16.2), (9.2, 15.2), w=1.8)
    p.line((12, 6), (12, 18), w=1.6)
def calculator(p):
    p.box(5, 2.5, 14, 19, 3, line=2); p.box(8, 6, 8, 3.6, 1)
    for x in (8.8, 12, 15.2):
        for y in (13, 17): p.dot(x, y, 1.25)
def shikaku(p):
    p.box(3, 3, 18, 18, 2.5, line=2); p.line((10, 4), (10, 20), w=1.8); p.line((10, 13), (20, 13), w=1.8); p.line((4, 16), (10, 16), w=1.8)
    p.dot(15, 8.5, 1.6); p.dot(6.6, 10, 1.3); p.dot(15, 17, 1.3)
icons = [assistant, alarm, radio, gear, timer, calendar, merge, shikaku, wifi, moon, update, info, sun,
         volume, turn, theme, play, stop, back, forward, screen,
         cloud, partly, fog, rain, storm, money, calculator]
for size in (22, 34):
    for i, paint in enumerate(icons):
        p = Pen(); paint(p)
        pack_glyph(0xE000 + i, size, size, p.image.resize((size, size), Image.LANCZOS))
Path("main/deskfont.bin").write_bytes(out)
