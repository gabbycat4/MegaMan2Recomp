import glob, collections, os
M=os.path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')
busy=collections.Counter(); nspr=collections.Counter()
fixed=collections.Counter(); totalmov=0
rot=collections.Counter()
for path in sorted(glob.glob(M+'/*/segment-*.oam')):
    scroll={}
    for line in open(path[:-4]+'.scroll'):
        p=line.split()
        if line[0]!='#' and len(p)>4:
            busy[int(p[2])]+=1
            try: scroll[int(p[0])]=int(p[4].split(':')[1].split(',')[0])
            except: pass
    prev=None; prevf=None
    for line in open(path):
        if line[0]=='#': prev=None; continue
        p=line.split(); f=int(p[0]); ents=p[1:65]
        vis=[(int(e[0:2],16),int(e[2:4],16),int(e[4:6],16),int(e[6:8],16),k) for k,e in enumerate(ents) if int(e[0:2],16)<0xEF]
        nspr[len(vis)//8*8]+=1
        if prev is not None and f==prevf+1 and f in scroll and f-1 in scroll:
            dx=(scroll[f]-scroll[f-1]+256)%512-256
            if dx!=0 and abs(dx)<=2:
                totalmov+=1
                ps={(y,t,a,x) for y,t,a,x,k in prev}
                for y,t,a,x,k in vis:
                    if (y,t,a,x) in ps: fixed[(t,a,x)]+=1
            # rotation: slot of the first energy-bar-like key
            pk={(y,t,a,x):k for y,t,a,x,k in prev}
            d=[(k-pk[(y,t,a,x)])%64 for y,t,a,x,k in vis if (y,t,a,x) in pk]
            if d: rot[collections.Counter(d).most_common(1)[0][0]]+=1
        prev=vis; prevf=f
print('busiest line count (sprites on one line : frames):',sorted(busy.items()))
print('visible sprites per frame (bucket of 8):',sorted(nspr.items()))
print('OAM slot shift of unchanged sprites frame to frame (shift:frames):',rot.most_common(8))
print('camera-moving frames',totalmov,'; sprites unchanged on screen while the camera moves (tile,attr,x : frames):')
for k,v in fixed.most_common(25): print('  tile %02X attr %02X x %3d : %d'%(k[0],k[1],k[2],v))
