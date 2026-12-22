import json,collections,statistics as st
T=collections.defaultdict(dict)
for l in open('/tmp/rep/probe.tsv'):
  a,s,v,k=l.rstrip('\n').split('\t');assert v=='0';d,i=a.split('__');k=json.loads(k);T[d][int(i),s]=(k['makespanSec'],k['lateCount'],k['setupTotalSec'])
dev={r[0]:r for r in json.load(open('/tmp/w/ext/dev.json'))}
A=[]
for d,x in sorted(T.items()):
  if any((i,s) not in x for i in range(11) for s in ("FIFO","MAKESPAN")): print("skip",d,len(x)); continue
  f=[x[i,'FIFO'][0] for i in range(11)];m=[x[i,'MAKESPAN'][0] for i in range(11)]
  g=[100*(1-b/a) for a,b in zip(f,m)];p=g[1:]
  lf=[x[i,'FIFO'][1] for i in range(11)];lm=[x[i,'MAKESPAN'][1] for i in range(11)]
  A.append((d,g[0],st.mean(p),min(p),max(p),100*(max(m)/min(m)-1),100*(max(f)/min(f)-1),lf[0],st.mean(lf[1:]),lm[0],st.mean(lm[1:]),max(lm)))
  print('%-28s imp base %.1f perm mean %.1f [%.1f,%.1f] | v05 spread %.2f%% fifo spread %.2f%% | late FIFO %d→%.1f, v05 %d→%.1f max %d'%A[-1])
print('n',len(A),'base mean %.2f perm mean %.2f'%(st.mean(a[1] for a in A),st.mean(a[2] for a in A)),'base>perm mean:',sum(a[1]>a[2] for a in A),'med range',st.median(a[4]-a[3] for a in A),'v05 spread med',st.median(a[5] for a in A),max(a[5] for a in A))
print('FIFO late base',sum(a[7] for a in A),'perm',sum(a[8] for a in A),'v05 late',sum(a[9] for a in A),sum(a[10] for a in A))
if A:json.dump(A,open('/tmp/w/ext/perm.json','w'))
