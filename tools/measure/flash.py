import glob, collections, os
M=os.path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')
def lum(c):
    c&=0x3F; row=c>>4; col=c&15
    if col>=0xD: return 0
    return [1,2,3,4][row] if col else [1.5,2.5,3.5,4][row]
ev=collections.Counter(); exs=[]; bgflash=collections.Counter(); chg=0; tot=0
full64=0
for path in sorted(glob.glob(M+'/*/segment-*.ppu')):
    prev=None; pf=None
    for line in open(path):
        if line[0]=='#': continue
        p=line.split()
        if len(p)<3 or p[1]!='pal': continue
        f=int(p[0]); pal=bytes.fromhex(p[2]); tot+=1
        if prev is not None and pf==f-1:
            d=[i for i in range(32) if pal[i]!=prev[i]]
            if d: chg+=1
            bgd=[i for i in d if i<16]
            # whole-background brightening: most bg entries up by >=1 row
            up=sum(1 for i in range(16) if i%4 and lum(pal[i])-lum(prev[i])>=1)
            if pal[0]!=prev[0]: bgflash[('bgcolor %02X->%02X'%(prev[0],pal[0]))]+=1
            if up>=6: ev['bg brighter (>=6 colours)']+=1; exs.append((path.split('/')[-2][-6:]+'/'+path.split('/')[-1][8:14],f,prev[:16].hex(),pal[:16].hex()))
            if len(bgd)==1: ev['one bg colour cycles']+=1
            if [i for i in d if i>=16]: ev['sprite palette change']+=1
        prev=pal; pf=f
print('frames',tot,'palette changed',chg)
print(ev.most_common())
print('background colour changes:',bgflash.most_common(10))
seg=collections.Counter(e[0] for e in exs); print('bright-flash frames by segment:',seg.most_common(12))
for e in exs[:6]: print(' ',e)
