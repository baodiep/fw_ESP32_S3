"""Pack the UI glyphs at 4 bits per pixel. Run at repo root with Pillow.

Optional argument: path to DejaVuSans-Bold.ttf when it is not installed.
"""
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
chars.update(c for c in Path("main/stations.h").read_text(encoding="utf-8") if ord(c)>127)
for size, alphabet in [(18, sorted(chars)), (26, "0123456789"), (76, "0123456789:-"), (130, "0123456789:-")]:
    font = ImageFont.truetype(face,size)
    for c in alphabet:
        w = round(font.getlength(c))
        width = (w+3)&~1
        h = size + 8
        image = Image.new("L", (width,h))
        ImageDraw.Draw(image).text((1,size+1),c,font=font,anchor="ls",fill=255)
        raw = image.tobytes()
        out.extend(pack("<HBBBB",ord(c),size,w,width,h))
        out.extend((a&240)+(b>>4) for a,b in zip(raw[::2],raw[1::2]))
Path("main/deskfont.bin").write_bytes(out)
