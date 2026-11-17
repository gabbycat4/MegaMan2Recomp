import pickle, collections
seqs=pickle.load(open('/tmp/seqs.pkl','rb'))
runs=[]
for path,s in seqs:
    i=0
    while i<len(s):
        if s[i]!=0 and abs(s[i])<=8:
            sg=1 if s[i]>0 else -1; j=i
            while j<len(s) and s[j]!=0 and abs(s[j])<=8 and (s[j]>0)==(sg>0): j+=1
            runs.append((path,i,[abs(v) for v in s[i:j]],sg)); i=j
        else: i+=1
print('runs',len(runs),' >=16:',sum(len(r[2])>=16 for r in runs),' >=60:',sum(len(r[2])>=60 for r in runs))
# speeds of long runs (skip first/last 4)
sp=collections.Counter()
for p,i,r,sg in runs:
    if len(r)>=24:
        mid=r[4:-4]; sp[round(sum(mid)/len(mid),3)]+=len(mid)
print('mean speed of long runs (px/frame : frames)', sorted(sp.items(),key=lambda x:-x[1])[:12])
# 8-frame windows inside long runs
w8=collections.Counter()
for p,i,r,sg in runs:
    if len(r)>=24:
        for k in range(4,len(r)-12,1): w8[tuple(r[k:k+8])]+=1
print('commonest 8-step windows'); 
for k,v in w8.most_common(12): print(' ',''.join(map(str,k)),v, sum(k)/8)
# example
for p,i,r,sg in runs:
    if len(r)>=60: print('example',p.split('/')[-2:],'start',i,'dir',sg,''.join(map(str,r[:64]))); break
pickle.dump(runs,open('/tmp/runs.pkl','wb'))
