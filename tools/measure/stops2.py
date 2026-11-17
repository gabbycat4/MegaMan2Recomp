import pickle, collections
seqs=pickle.load(open('/tmp/seqs.pkl','rb'))
c=collections.Counter(); ex=[]
for path,s in seqs:
    n=len(s)
    for i in range(24,n-8):
        if s[i-1]!=0 and abs(s[i-1])<=2 and all(v==0 for v in s[i:i+8]):
            pre=''.join(str(abs(v)) for v in s[i-24:i])
            if pre.endswith('0101') or pre.endswith('1101'):
                c[pre]+=1
                if len(ex)<6: ex.append((path.split('/')[-1],i,pre))
for k,v in c.most_common(10): print(k,v)
for e in ex: print(e)
# how long are the 0.5px tails: count trailing alternating pattern length
tail=collections.Counter()
for path,s in seqs:
    n=len(s)
    for i in range(1,n-8):
        if s[i-1]!=0 and abs(s[i-1])<=2 and all(v==0 for v in s[i:i+8]):
            j=i-1; L=0
            while j>=1 and abs(s[j])==1 and s[j-1]==0: L+=1; j-=2
            if L: tail[L]+=1
print('half-speed tail length (number of 1-steps in 1,0,1,0 before the stop):',sorted(tail.items())[:20])
