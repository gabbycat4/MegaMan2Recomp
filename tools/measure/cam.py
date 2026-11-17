import glob, re, collections, sys
M='/'.join([__import__('os').path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')])
def frames(path):
    out=[]
    for line in open(path):
        if line.startswith('#'): out.append(None); continue
        p=line.split()
        if len(p)<5: continue
        f=int(p[0]); nb=int(p[3]); bands=p[4:4+min(nb,32)]
        b0=bands[0]
        if b0.endswith('off') : out.append((f,None,None,nb)); continue
        m=re.match(r'(\d+):(\d+),(\d+)',b0); out.append((f,int(m.group(2)),int(m.group(3)),nb))
    return out
hx=collections.Counter(); hy=collections.Counter(); nbands=collections.Counter()
runs=[]; seqs=[]
for path in sorted(glob.glob(M+'/*/segment-*.scroll')):
    fr=frames(path); prev=None; cur=[]
    for e in fr:
        if e is None or e[1] is None: prev=None; continue
        nbands[e[3]]+=1
        if prev and e[0]==prev[0]+1:
            dx=(e[1]-prev[1]+256)%512-256; dy=(e[2]-prev[2]); hx[dx]+=1; hy[dy]+=1
            cur.append(dx)
        else:
            if cur: seqs.append((path,cur))
            cur=[]
        prev=e
    if cur: seqs.append((path,cur))
print('bands per frame', sorted(nbands.items())[:10])
print('dx', sorted(hx.items()))
print('dy', sorted(hy.items())[:40])
import pickle; pickle.dump(seqs,open('/tmp/seqs.pkl','wb'))
