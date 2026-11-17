import glob, collections, os
M=os.path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')
xs=collections.Counter(); ys=collections.Counter(); other=collections.Counter(); oex=[]
cam=collections.Counter()
for path in sorted(glob.glob(M+'/*/segment-*.oam')):
    scroll={}
    for line in open(path[:-4]+'.scroll'):
        p=line.split()
        if line[0]!='#' and len(p)>4 and not p[4].endswith('off'):
            scroll[int(p[0])]=int(p[4].split(':')[1].split(',')[0])
    prev=None; pf=None
    for line in open(path):
        if line[0]=='#': prev=None; continue
        p=line.split(); f=int(p[0])
        vis=[(int(e[0:2],16),int(e[2:4],16),int(e[4:6],16),int(e[6:8],16)) for e in p[1:65] if int(e[0:2],16)<0xEF]
        for y,t,a,x in vis:
            if 0x87<=t<=0x8B:
                if x in (16,24,40): xs[(x,a&3)]+=1; ys[y]+=1
                else:
                    other[(t,a,x)]+=1
                    if len(oex)<5: oex.append((path.split('/')[-1],f,'%02X %02X %02X %02X'%(y,t,a,x)))
        # two-camera table: sprites that are 'still in the world' = moved exactly -dx this frame and -dx_prev last frame?
        if prev is not None and pf==f-1 and all(k in scroll for k in (f,f-1,f-2)):
            d0=(scroll[f]-scroll[f-1]+256)%512-256; d1=(scroll[f-1]-scroll[f-2]+256)%512-256
            if 0<abs(d0)<=2 or 0<abs(d1)<=2:
                pk=collections.defaultdict(list)
                for y,t,a,x in prev: pk[(t,a,y)].append(x)
                for y,t,a,x in vis:
                    if 0x87<=t<=0x8B: continue
                    c=pk.get((t,a,y))
                    if c and len(c)==1:
                        ds=x-c[0]
                        if abs(ds)<=3: cam[(d1,d0,ds)]+=1
        prev=vis; pf=f
print('energy-bar columns (x, palette : sprite-frames):',sorted(xs.items()))
print('bar Y range',min(ys),max(ys),' rows',sorted(ys))
print('tiles 87-8B elsewhere:',sum(other.values()), other.most_common(8), oex)
print('two-camera table: scenery steps (t-1, t) -> a same-tile sprite\'s screen step (count)')
tab=collections.defaultdict(collections.Counter)
for (d1,d0,ds),v in cam.items(): tab[(d1,d0)][ds]+=v
for k in sorted(tab, key=lambda k:-sum(tab[k].values()))[:10]: print(' ',k, dict(tab[k].most_common(5)))
