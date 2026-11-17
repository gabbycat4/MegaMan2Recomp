import sys, collections
# follow each fireball (2x2 of $DB/$DC, palette any) by its path: predecessor = last frame's ball
# whose step to this one is within the arc's range (dx -6..-1, dy -2..6), nearest.
F=collections.defaultdict(list)
for line in sys.stdin:
    p=line.split()
    if p[0]=='S' and p[5] in ('db','dc'):
        F[(int(p[1]),int(p[2]))].append((int(p[7]),int(p[4]),float(p[8]),float(p[9])))
def balls(s):
    pos={(x,y):(dx,dy) for x,y,dx,dy in s}
    return {(x,y):pos[(x,y)] for x,y,_,_ in s if (x+8,y) in pos and (x,y+8) in pos and (x+8,y+8) in pos}
frames=sorted(set(f for f,ph in F))
prevb=None; pics=back=jump=0
for f in frames:
    cur=[balls(F[(f,ph)]) for ph in range(4)]
    if prevb is not None and cur[0]:
        for (x,y),d0 in cur[0].items():
            cand=[(abs(x-px)+abs(y-py),(px,py)) for (px,py) in prevb if -6<=x-px<=-1 and -2<=y-py<=6]
            if not cand: continue
            pp=min(cand)[1]; ex,ey=x-pp[0],y-pp[1]
            seq=[prevb[pp]]+[c.get((x,y)) for c in cur]
            if None in seq: continue
            for a,b in zip(seq,seq[1:]):
                pics+=1; sx,sy=b[0]-a[0],b[1]-a[1]
                if sx*ex<-0.01 or sy*ey<-0.01: back+=1
                if abs(sx)>abs(ex)*0.75+0.6 or abs(sy)>abs(ey)*0.75+0.6: jump+=1
    prevb=cur[3] if cur[3] else None
print('fireball pictures %d  backwards %d  jumps %d'%(pics,back,jump))
