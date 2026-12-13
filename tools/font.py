"""Pack the UI glyphs at 4 bits per pixel. Run at repo root with Pillow."""
from pathlib import Path
from struct import pack
from PIL import Image, ImageDraw, ImageFont

chars = set("".join(chr(i) for i in range(32, 127)))
chars.update(c for c in Path("main/ui.cpp").read_text() if ord(c)>127)
out = bytearray()
for size, alphabet in [(18, sorted(chars)), (76, "0123456789:-")]:
    font = ImageFont.truetype("DejaVuSans-Bold.ttf",size)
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
