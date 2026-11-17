import sys, collections
# stdin: harness dump of one piece. Face = tile 00, palette 1. Body piece = nearest palette-0 sprite above/around it.
seg=sys.argv[1]; bad=collections.Counter(); tot=0; ex=[]
cur=None; sprites=[]
def check(key, sprites):
    global tot
    faces=[s for s in sprites if s[2]=='00' and int(s[3],16)&3==1]
    if len(faces)!=1: return
    fc=faces[0]
    body=[s for s in sprites if int(s[3],16)&3==0 and abs(s[4]-fc[4])<=8 and abs(s[1]-fc[1])<=8 and s is not fc]
    if not body: return
    b=min(body,key=lambda s:abs(s[4]-fc[4])+abs(s[1]-fc[1]))
    grel=(fc[4]-b[4], fc[1]-b[1]); drel=(fc[5]-b[5], fc[6]-b[6])
    d=max(abs(grel[0]-drel[0]),abs(grel[1]-drel[1])); tot+=1
    if d>0.3:
        bad[round(d)]+=1
        if len(ex)<8: ex.append((key, 'face', fc[2:5],'body',b[2:5], 'game rel', grel, 'drawn rel', tuple(round(v,2) for v in drel), 'ok', fc[7], b[7]))
for line in sys.stdin:
    p=line.split()
    if p[0]=='P':
        if cur is not None: check(cur, sprites)
        cur=(int(p[1]),int(p[2])); sprites=[]
    else:
        sprites.append((int(p[3]),int(p[4]),p[5],p[6],int(p[7]),float(p[8]),float(p[9]),int(p[10])))
if cur is not None: check(cur, sprites)
n=sum(bad.values())
if n: 
    print(seg, 'pictures with face+body', tot, 'face off its spot >0.3 px:', n, dict(sorted(bad.items())))
    for e in ex[:4]: print('   ', e)
