# Rebuild the smoothed background pictures of a vertical scroll from the NES's own frames
# (shots/segment-N_<abs>.png, every frame) and the harness's per-picture scenery offsets,
# with draw_smooth's row logic (k=1). mode: 'old' = no history, 'new' = history fix.
import sys, collections
from PIL import Image, ImageDraw
dump, shots, base, f0, f1, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), sys.argv[6]
P={}
for line in open(dump):
    p=line.split()
    if p[0]=='P': P[(int(p[1]),int(p[2]))]=(float(p[4]),int(p[6]))
# camera y per frame: cumulative cam dy
cy={}; c=0
for (f,ph) in sorted(P):
    if ph==0: c+=P[(f,ph)][1]; cy[f]=c
def nes(f): return Image.open('%s/segment-%06d_%05d.png'%(shots,int(sys.argv[7]),base+f)).convert('RGB')
TOP,BOT=8,231
rows=[]
for f in range(f0,f1+1):
    cur=nes(f); hist=[(nes(f-1),cy[f-1]),(nes(f-2),cy[f-2])]
    for ph in range(4):
        bgy=P[(f,ph)][0]; koy=round(cy[f]-bgy)       # band_offset_y (px, + = drawn lower)
        for mode in ('old','new'):
            im=Image.new('RGB',(256,224)); bad=0
            for y in range(224):
                yn=max(0,min(239,TOP+y-koy)); src=cur; yy=yn
                if mode=='new' and koy and (yn<TOP or yn>BOT):
                    found=False
                    for h,(him,hy) in enumerate(hist):
                        yh=cy[f]+yn-hy
                        if TOP<=yh<=BOT: src=him; yy=yh; found=True; break
                    if not found: yy=max(TOP,min(BOT,yn))
                if src is cur and (yy<TOP or yy>BOT): bad+=1
                im.paste(src.crop((0,yy,256,yy+1)),(0,y))
            rows.append((f,ph,mode,koy,bad,im))
print('pictures with hidden NES lines on screen: old %d, new %d'%(sum(1 for r in rows if r[2]=='old' and r[4]), sum(1 for r in rows if r[2]=='new' and r[4])))
print('worst old:',max((r[4],r[0],r[1],r[3]) for r in rows if r[2]=='old'))
sel=[r for r in rows if r[1]==0 and r[0]%4==0]
W,H=256,224; s=Image.new('RGB',(2*W+10, (len(sel)//2)*(H+14)),'white'); d=ImageDraw.Draw(s)
pairs=[(sel[i],sel[i+1]) for i in range(0,len(sel),2)]
for k,(a,b) in enumerate(pairs):
    y=k*(H+14); s.paste(a[5],(0,y+14)); s.paste(b[5],(W+10,y+14)); d.text((2,y),'frame %d  koy %d  OLD (hidden lines: %d)'%(a[0],a[3],a[4]),fill='black'); d.text((W+12,y),'NEW',fill='black')
s.save(out)
