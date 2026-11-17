import sys
# replays the backdrop byte from a .ppu log through flash_frame_soften()'s rules (Steady glow)
HOLD,GLOW,FADE=10,0.25,8
dark=lambda v: v<0x10 or (v&0xF)>=0xD
light=lambda v: v>=0x20 and (v&0xF)<0xD
base=0x0F; age=99; glow=0.0; out=[]
for line in open(sys.argv[1]):
    p=line.split()
    if line[0]=='#' or len(p)<3 or p[1]!='pal': continue
    f=int(p[0]); bd=int(p[2][0:2],16)
    white = bd!=base and light(bd) and dark(base)
    if not white: base=bd
    age = 0 if white else min(age+1,99)
    target = GLOW if age<=HOLD else 0
    glow = min(target, glow+GLOW/3) if target>glow else max(target, glow-GLOW/FADE)
    out.append((f,white,glow))
a,b=int(sys.argv[2]),int(sys.argv[3])
s=[(f,w,g) for f,w,g in out if a<=f<=b]
print('game  :',''.join('W' if w else '.' for f,w,g in s))
print('glow %:',' '.join('%d'%round(g*100) for f,w,g in s))
