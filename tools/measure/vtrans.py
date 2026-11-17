import sys, collections
# per picture: scenery Y, and Mega Man (lowest-slot sprite with tile < $50 palette 0 near screen X 100-160) drawn screen Y + world Y
P={}; S=collections.defaultdict(list)
for line in sys.stdin:
    p=line.split()
    if p[0]=='P': P[(int(p[1]),int(p[2]))]=(float(p[3]),float(p[4]))
    else: S[(int(p[1]),int(p[2]))].append((int(p[3]),int(p[4]),p[5],int(p[6],16),int(p[7]),float(p[8]),float(p[9])))
keys=sorted(P); prev=None; rows=[]
for k in keys:
    mm=[s for s in S[k] if int(s[2],16)<0x50 and s[3]&3==0]
    mm.sort(key=lambda s:(s[2],s[4],s[1]))
    m=mm[0] if mm else None
    bgy=P[k][1]
    rows.append((k,bgy,m))
out=[]
for i in range(1,len(rows)):
    (k,bgy,m),(k0,bgy0,m0)=rows[i],rows[i-1]
    sb=bgy-bgy0
    sm=(m[6]-m0[6]) if (m and m0 and m[2]==m0[2]) else None
    out.append('%d.%d bg%+.2f mm%s'%(k[0],k[1],sb,'%+.2f'%sm if sm is not None else ' --'))
for i in range(0,len(out),8): print(' | '.join(out[i:i+8]))
