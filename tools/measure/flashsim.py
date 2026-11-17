import sys
HOLD,GLOW,FADE,MAXRUN=10,0.25,8,12
dark=lambda v: v<0x10 or (v&0xF)>=0xD
light=lambda v: v>=0x20 and (v&0xF)<0xD
grey=lambda v: (v&0xF)==0 or (v&0xF)>=0xD
base=0x0F; age=99; glow=0.0; run=0; others=None; whole_prev=False; out=[]
for line in open(sys.argv[1]):
    p=line.split()
    if line[0]=='#' or len(p)<3 or p[1]!='pal': continue
    f=int(p[0]); pal=bytes.fromhex(p[2]); bd=pal[0]
    now=bytes(pal[i] if i&3 else 0 for i in range(32))
    scene = others is not None and now!=others; others=now
    g=sum(1 for i in range(16) if grey(now[i]) or not i&3)
    whole = scene and g>=14
    white = (not scene or whole) and bd!=base and light(bd) and dark(base)
    whole_prev = white and (whole or (whole_prev and not scene))
    run = run+1 if white else 0
    if run>MAXRUN: white=False; run=0; age=99; glow=0
    if not white: base=bd
    age = 0 if white else min(age+1,99)
    target = GLOW if age<=HOLD else 0
    glow = min(target, glow+GLOW/3) if target>glow else max(target, glow-GLOW/FADE)
    out.append((f,white,whole_prev,glow))
n=sum(1 for o in out if o[1]); w=sum(1 for o in out if o[2]); m=sum(1 for o in out if o[3]>0)
print('%-45s flash frames %3d (whole-palette %3d), glowing %3d of %d'%(sys.argv[1].split('measure/')[-1],n,w,m,len(out)))
