import sys,collections
# follow each shield leaf (its tile-$F5 piece, any flip) by nearest game position (<=14 px), report drawn jumps > 2 px
F=collections.defaultdict(list)
for line in sys.stdin:
    p=line.split()
    if p[0]=='S' and p[5]=='f5': F[(int(p[1]),int(p[2]))].append((int(p[7]),int(p[4]),float(p[8]),float(p[9])))
frames=sorted(set(f for f,ph in F))
tracks=[]  # each: last game pos, last drawn
jumps=0; pics=0; ex=[]
prev=None
for f in frames:
    for ph in range(4):
        cur=F.get((f,ph),[])
        if prev is not None and cur:
            for s in cur:
                if ph==0:
                    c=[q for q in prev if abs(q[0]-s[0])+abs(q[1]-s[1])<=14]
                else:
                    c=[q for q in prev if (q[0],q[1])==(s[0],s[1])]
                if len(c)!=1: continue
                q=c[0]; d=max(abs(s[2]-q[2]),abs(s[3]-q[3])); pics+=1
                if d>2.0:
                    jumps+=1
                    if len(ex)<6: ex.append((f,ph,(s[0],s[1]),'drawn %.1f,%.1f -> %.1f,%.1f'%(q[2],q[3],s[2],s[3])))
        if cur: prev=cur
print('leaf pictures %d, drawn jumps > 2 px: %d'%(pics,jumps)); [print('  ',e) for e in ex]
