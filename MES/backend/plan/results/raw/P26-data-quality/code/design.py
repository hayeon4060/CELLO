import random,itertools,json,math,collections
F={'규모':['10','30','60','120'],'차종 구성':['균등','공장 비중','한 차종 집중','동력 편중','FINAL 부하'],'옵션 비율':['낮음','기본','높음'],'차종·옵션 관계':['독립','연관'],'주문 묶음':['1대','2~4대','8~12대','1~12대'],'납기':['여유','빠듯','초과','긴급 집중'],'입력 순서':['무작위','차종별 뭉침','긴급 주문이 뒤']}
K=list(F);full=math.prod(len(v) for v in F.values())
pairs=sum(len(F[a])*len(F[b]) for a,b in itertools.combinations(K,2))
print('full',full,'without size',full//4,'pairs',pairs,'main df',sum(len(v)-1 for v in F.values()),'2fi df',sum((len(F[a])-1)*(len(F[b])-1) for a,b in itertools.combinations(K,2)))
def score(D):
  s=0
  for a,b in itertools.combinations(K,2):
    c=collections.Counter((r[a],r[b]) for r in D);e=len(D)/(len(F[a])*len(F[b]))
    s+=sum((c[x,y]-e)**2/e for x in F[a] for y in F[b])+50*sum(c[x,y]==0 for x in F[a] for y in F[b])
  return s
def cov(D): return sum(len({(r[a],r[b]) for r in D}) for a,b in itertools.combinations(K,2))
def make(n,sizes,seed,tries=4,mv=6000):
  best=None
  for t in range(tries):
    R=random.Random(f'{seed}/{t}');col={}
    for k in K:
      base=sum([[l]*c for l,c in sizes.items()],[]) if k=='규모' else [F[k][i%len(F[k])] for i in range(n)]
      R.shuffle(base);col[k]=base
    D=[{k:col[k][i] for k in K} for i in range(n)];s=score(D);T=2.
    for m in range(mv):
      k=R.choice(K);i,j=R.sample(range(n),2)
      if D[i][k]==D[j][k]:continue
      D[i][k],D[j][k]=D[j][k],D[i][k];u=score(D)
      if u<=s or R.random()<math.exp((s-u)/T):s=u
      else:D[i][k],D[j][k]=D[j][k],D[i][k]
      T*=.999
    if best is None or s<best[0]:best=(s,D)
  return best
out={}
for n,z in((16,(4,4,4,4)),(24,(4,4,12,4)),(32,(6,6,14,6)),(36,(6,6,18,6)),(48,(8,8,24,8)),(60,(12,12,24,12))):
  s,D=make(n,dict(zip(F['규모'],z)),f'dev-design-{n}',2,3000);out[n]=D;print(n,'pairs covered',cov(D),'/',pairs,round(s,1),flush=True)
json.dump(out,open('/tmp/w/ext/design.json','w'),ensure_ascii=False)
