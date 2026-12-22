"""Generate uppercase airport glyphs from the Nunito variable font."""
from pathlib import Path
from PIL import ImageFont
import hashlib

path=Path('.tools/Nunito.ttf')
if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest()!='bb55a5ca5c2042335b3991af27c4d0705d0ef41cac6164ac737fd8f2a1e85207':
    raise SystemExit('Provide the reviewed Google Fonts ofl/nunito/Nunito[wght].ttf in .tools/Nunito.ttf')
with open('src/airport_font.h','w') as out:
    print('''// Nunito, Copyright 2014 The Nunito Project Authors.
// SIL Open Font License 1.1, see fonts/Nunito-OFL.txt.
#pragma once
#include "inter.h"
namespace airportFont {''',file=out)
    for name,size in [('title',22),('tile',18)]:
        font=ImageFont.truetype(str(path),size)
        font.set_variation_by_axes([840])
        pixels=[]
        print('constexpr inter::Glyph '+name+'[] = {',file=out)
        for char in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789':
            mask,(x,y)=font.getmask2(char,anchor='ls')
            w,h=mask.size
            print(f'    {{{len(pixels)},{x},{y},{w},{h},{round(font.getlength(char))}}},',file=out)
            pixels.extend((alpha+8)//17 for alpha in mask)
        pixels.append(0)
        packed=[(a<<4)|b for a,b in zip(pixels[::2],pixels[1::2])]
        print('};\nconstexpr uint8_t '+name+'Bits[] = {',file=out)
        for i in range(0,len(packed),24):
            print('    '+','.join(map(str,packed[i:i+24]))+',',file=out)
        print('};',file=out)
    print('}',file=out)
