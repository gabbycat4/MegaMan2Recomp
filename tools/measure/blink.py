import glob, collections, os
M=os.path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')
# per segment: presence of Mega Man-like keys; generic: per (tile,attr&3) presence string
alt=collections.Counter(); cad=collections.Counter(); ex=[]
for path in sorted(glob.glob(M+'/*/segment-*.oam')):
    pres=collections.defaultdict(list); frames=[]
    for line in open(path):
        if line[0]=='#': continue
        p=line.split(); frames.append(int(p[0]))
        keys={(int(e[2:4],16),int(e[4:6],16)&3) for e in p[1:65] if int(e[0:2],16)<0xEF}
        for k in keys: pres[k].append(len(frames)-1)
    n=len(frames)
    for k,idx in pres.items():
        s=['0']*n
        for i in idx: s[i]='1'
        s=''.join(s)
        for pat,name in (('10101010','1on1off'),('11001100','2on2off'),('11101110','3on1off'),('10011001','2on2off')):
            c=s.count(pat)
            if c: cad[name]+=c; alt[(k,name)]+=c
            if c and name=='1on1off' and len(ex)<1000: ex.append((path.split('/')[-2][-6:]+'/'+path.split('/')[-1][8:14],'%02X/%d'%k,c))
print('blink cadences (8-frame windows):',cad.most_common())
print('top blinking tiles:')
for (k,name),v in alt.most_common(15): print('  tile %02X pal %d %s %d'%(k[0],k[1],name,v))
seg=collections.Counter(e[0] for e in ex); print('segments with most 1-on-1-off:',seg.most_common(8))
