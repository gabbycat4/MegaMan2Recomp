import pickle, collections
seqs=pickle.load(open('/tmp/seqs.pkl','rb'))
starts=collections.Counter(); stops=collections.Counter(); gaps=collections.Counter(); gapctx=[]
for path,s in seqs:
    n=len(s)
    for i in range(1,n):
        # start from rest: >=8 zeros before, then motion of 1.375 type
        if s[i]!=0 and abs(s[i])<=2 and i>=8 and all(v==0 for v in s[i-8:i]) and i+8<=n:
            starts[''.join(str(abs(v)) for v in s[i:i+8])]+=1
        if s[i-1]!=0 and abs(s[i-1])<=2 and s[i]==0 and i>=8 and i+8<=n and all(v==0 for v in s[i:i+8]):
            stops[''.join(str(abs(v)) for v in s[i-8:i])]+=1
    # zeros inside walking: motion,0..k,motion same sign, both sides >=8 nonzero small steps
    i=0
    while i<n:
        if s[i]==0:
            j=i
            while j<n and s[j]==0: j+=1
            k=j-i
            if i>=8 and j+8<=n and k<=4:
                L=s[i-8:i]; R=s[j:j+8]
                if all(0<abs(v)<=2 for v in L+R) and (L[-1]>0)==(R[0]>0):
                    gaps[k]+=1; gapctx.append((path.split('/')[-2][-6:],path[-18:-7],''.join(str(abs(v)) for v in L),k,''.join(str(abs(v)) for v in R)))
            i=j
        else: i+=1
print('starts from rest (first 8 steps):'); [print(' ',k,v) for k,v in starts.most_common(8)]
print('stops (last 8 steps):'); [print(' ',k,v) for k,v in stops.most_common(8)]
print('short pauses inside walks (frames:count)',sorted(gaps.items()))
for g in gapctx[:12]: print(' ',g)
