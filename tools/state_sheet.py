#!/usr/bin/env python3
"""state_sheet.py DIR OUT.png STEP - contact sheet of the pictures saved in
cycreplay .state checkpoints (every STEP-th segment). Reads the PICI chunk."""
import struct, glob, sys, re
from PIL import Image, ImageDraw
PAL = bytes.fromhex(
"7c7c7c0000fc0000bc4428bc940084a80020a81000881400503000007800006800005800004058000000000000000000"
"bcbcbc0078f80058f86844fcd800cce40058f83800e45c10ac7c0000b80000a80000a8440088880000000000000000"
"f8f8f83cbcfc6888fc9878f8f878f8f85898f87858fca04460b800b8f81858d85458f8980000e8d8787878000000000000"
"fcfcfca4e4fcb8b8f8d8b8f8f8b8f8f8a4c0f0d0b0fce0a8f8d878d8f878b8f8b8b8f8d800fcfcf8d8d8000000000000")
def pic(path):
    d=open(path,'rb').read(); i=32
    while i+8<=len(d):
        tag=d[i:i+4]; n=struct.unpack('<I',d[i+4:i+8])[0]
        if tag==b'PICI':
            px=struct.unpack('<%dH'%(n//2),d[i+8:i+8+n]); break
        i+=8+n
    im=Image.new('RGB',(256,240)); im.putdata([tuple(PAL[(c&63)*3:(c&63)*3+3]) for c in px]); return im
fs=sorted(glob.glob(sys.argv[1]+'/*.cycreplay.state'))[::int(sys.argv[3])]
W,H=128,120; cols=8; rows=(len(fs)+cols-1)//cols
s=Image.new('RGB',(cols*W,rows*(H+12)),'white'); d=ImageDraw.Draw(s)
for k,f in enumerate(fs):
    n=re.search(r'-(\d{6})\.cycreplay',f).group(1)
    x=(k%cols)*W; y=(k//cols)*(H+12)
    s.paste(pic(f).resize((W,H)),(x,y+12)); d.text((x+2,y),n,fill='black')
s.save(sys.argv[2]); print(len(fs))
