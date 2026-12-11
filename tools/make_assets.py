#!/usr/bin/env python3
"""Generate source-controlled test assets; no third-party anime artwork."""
from pathlib import Path
import struct
from PIL import Image, ImageDraw, ImageFont
ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'psp-client' / 'assets'
MEDIA = ROOT / 'media'
FONT = Path('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc')

def main():
    ASSETS.mkdir(exist_ok=True, parents=True); MEDIA.mkdir(exist_ok=True, parents=True)
    font = ImageFont.truetype(str(FONT), 15, index=1)
    latin = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf',13)
    # Unicode codepoint, advance, 16x18 pixels at 2 bits/pixel.
    codes = list(range(32,127)) + list(range(0x3040,0x3100)) + list(range(0x3130,0x3190)) + list(range(0xAC00,0xD7A4))
    with (ASSETS/'font.bin').open('wb') as f:
        f.write(struct.pack('<4sI', b'AFN1', len(codes)))
        for cp in codes:
            image=Image.new('L',(16,18)); d=ImageDraw.Draw(image)
            d.text((0,0) if cp<127 else (0,-2),chr(cp),font=latin if cp<127 else font,fill=255)
            pixels=list(image.getdata()); packed=bytearray()
            for i in range(0,len(pixels),4):
                packed.append(sum(min(3,(pixels[i+j]+42)//85)<<(j*2) for j in range(4)))
            f.write(struct.pack('<IB',cp,8 if cp<127 else 16));f.write(packed)
    palettes=[('#573684','#d9a4f2'),('#164754','#89d5c2'),('#48452b','#d4c977'),('#3c315e','#a489d3'),('#1c455a','#87c6e8'),('#69372c','#efbb85'),('#394166','#a5bad8'),('#32554e','#c3e3dd'),('#663a4f','#e3abc0')]
    titles=['SKY LANTERN','QUIET WEATHER','MECHA CLUB','PAPER MOON','TIDEPOOL RADIO','CLOCKWORK','ORBITING BENTO','LAST SNOW','NAPPING DRAGON']
    small=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',9)
    for n,(dark,light) in enumerate(palettes,1):
        im=Image.new('RGB',(96,128),dark);d=ImageDraw.Draw(im)
        d.ellipse((35,-17,126,74),fill=light)
        for k in range(5): d.line((-20,80+k*10,118,29+k*20),fill=light,width=1)
        d.rectangle((5,88,91,122),fill=dark)
        d.text((9,93),titles[n-1].split()[0],font=small,fill='white')
        d.text((9,108),'TEST CATALOG',font=small,fill=light)
        for dest in [ASSETS/f'poster{n:03}.jpg',MEDIA/f'poster{n:03}.jpg']: im.save(dest,quality=82,progressive=False)
    print('font bytes', (ASSETS/'font.bin').stat().st_size, 'posters',len(palettes))
if __name__=='__main__':main()
