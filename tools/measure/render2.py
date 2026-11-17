# like render.py; 'new2': during vertical scrolls the lines within EXTRA of the crop edge
# also count as unclean (the game's own garbage), history of 4 frames, used even at koy 0.
import sys
from PIL import Image, ImageDraw
dump, shots, base, f0, f1, out, seg = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), sys.argv[6], int(sys.argv[7])
P={}
for line in open(dump):
    p=line.split()
    if p[0]=='P': P[(int(p[1]),int(p[2]))]=(float(p[4]),int(p[6]))
cy={}; c=0; moved={}
for (f,ph) in sorted(P):
    if ph==0: c+=P[(f,ph)][1]; cy[f]=c; moved[f]=P[(f,ph)][1]!=0
cache={}
def nes(f):
    if f not in cache: cache[f]=Image.open('%s/segment-%06d_%05d.png'%(shots,seg,base+f)).convert('RGB')
    return cache[f]
TOP,BOT,EXTRA=8,231,8
stats={'new':[0,0],'new2':[0,0]}; pics=[]
for f in range(f0,f1+1):
    vs=any(moved.get(g,False) for g in range(f-3,f+1))
    cur=nes(f); hist=[(nes(f-h),cy[f-h]) for h in range(1,5)]
    for ph in range(4):
        koy=round(cy[f]-P[(f,ph)][0])
        for mode,(c0,c1,nh,need_k) in (('new',(TOP,BOT,2,True)),('new2',((TOP+EXTRA,BOT-EXTRA,4,False) if vs else (TOP,BOT,2,True)))):
            im=Image.new('RGB',(256,224)); garb=0
            for y in range(224):
                yn=max(0,min(239,TOP+y-koy)); src=cur; yy=yn
                if (koy or not need_k) and (yn<c0 or yn>c1):
                    for him,hy in hist[:nh]:
                        yh=cy[f]+yn-hy
                        if c0<=yh<=c1: src=him; yy=yh; break
                    else:
                        yy=max(TOP,min(BOT,yn))
                if src is cur and yy>BOT-EXTRA and vs: garb+=1      # a garbage-zone line of the live frame on screen
                im.paste(src.crop((0,yy,256,yy+1)),(0,y))
            stats[mode][0]+=1; stats[mode][1]+=garb
            if ph==0 and f%6==0: pics.append((f,mode,koy,garb,im))
print('rows from the game\'s garbage zone (lines %d-%d, live frame) on screen, summed over pictures:'%(BOT-EXTRA+1,BOT))
for m,(n,g) in stats.items(): print('  %-5s pictures %d, garbage rows %d'%(m,n,g))
W,H=256,224; pairs=[(pics[i],pics[i+1]) for i in range(0,len(pics)-1,2)]
s=Image.new('RGB',(2*W+10,len(pairs)*(H+14)),'white'); d=ImageDraw.Draw(s)
for k,(a,b) in enumerate(pairs):
    y=k*(H+14); s.paste(a[4],(0,y+14)); s.paste(b[4],(W+10,y+14))
    d.text((2,y),'frame %d koy %d  current (garbage rows %d)'%(a[0],a[2],a[3]),fill='black'); d.text((W+12,y),'16-line edge (garbage rows %d)'%b[3],fill='black')
s.save(out)
