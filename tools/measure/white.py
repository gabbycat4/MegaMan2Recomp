import glob, collections, os
M=os.path.expanduser('~/mnt/Projects/megaman2recomp/build-play/diagnostics/measure')
for path in sorted(glob.glob(M+'/*/segment-*.ppu')):
    s=[]; f0=None
    for line in open(path):
        p=line.split()
        if line[0]=='#' or len(p)<3 or p[1]!='pal': continue
        f=int(p[0]); pal=bytes.fromhex(p[2])
        if f0 is None: f0=f
        s.append((f,pal[0]))
    w=[f for f,c in s if c in (0x30,0x20)]
    if w:
        seq=''.join('W' if c in (0x30,0x20) else ('.' if c==0x0F else '?') for f,c in s if w[0]-4<=f<=w[-1]+4)
        print(path.split('/')[-2][-6:], path.split('/')[-1][8:14], 'white frames',len(w),'span',w[-1]-w[0]+1,'from frame-in-piece',w[0]-f0, seq[:90])
