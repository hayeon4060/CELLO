import random,itertools,json,math,collections,sys
F={'규모':['10','30','60','120'],'차종 구성':['균등','공장 비중','한 차종 집중','동력 편중','FINAL 부하 높음'],'옵션 비율':['낮음','기본','높음'],'차종·옵션 관계':['독립','연관'],'주문 묶음':['1대','2~4대','8~12대','1~12대'],'납기':['여유','빠듯','긴급 집중','날짜 단위'],'입력 순서':['무작위','차종별 뭉침','긴급 주문이 뒤']}
BAD={('규모','10','주문 묶음','8~12대'),('규모','10','납기','날짜 단위'),('규모','30','납기','날짜 단위')}
K=list(F);P=list(itertools.combinations(K,2))
pairs=sum(len(F[a])*len(F[b]) for a,b in P)-len(BAD)
df=[len(v)-1 for v in F.values()]
def bad(r): return any(r[a]==x and r[b]==y for a,x,b,y in BAD)
def cov(D): return sum(len({(r[a],r[b]) for r in D}) for a,b in P)
def score(D):
  s=0
  for a,b in P:
    c=collections.Counter((r[a],r[b]) for r in D);e=len(D)/(len(F[a])*len(F[b]))
    s+=sum((c[x,y]-e)**2/e for x in F[a] for y in F[b])+50*sum(c[x,y]==0 for x in F[a] for y in F[b])
  return s+500*sum(bad(r) for r in D)
def make(n,z,seed,tries,mv):
  best=None
  for t in range(tries):
    R=random.Random(f'{seed}/{t}');col={}
    for k in K:
      b=sum([[l]*c for l,c in zip(F[k],z)],[]) if k=='규모' else [F[k][i%len(F[k])] for i in range(n)]
      R.shuffle(b);col[k]=b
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
if __name__=='__main__':
  print('full',math.prod(map(len,F.values())),'pairs',pairs,'main df',sum(df),'2fi',sum(a*b for a,b in itertools.combinations(df,2)))
  for n,z,seed in((22,(5,5,7,5),'throwaway-22'),(32,(6,6,14,6),'dev-design-v2-32'),(42,(9,9,15,9),'throwaway-42')):
    s,D=make(n,z,seed,3,4000);print(n,cov(D),'/',pairs,'infeasible',sum(map(bad,D)),flush=True)
    if n==32: json.dump(D,open('/tmp/s/dev32v2.json','w'),ensure_ascii=False,indent=1);print({k:dict(collections.Counter(r[k] for r in D)) for k in K})
  # 무작위 추출과 비교
  R=random.Random('rand')
  for n in(32,42):
    x=[]
    for _ in range(300):
      D=[]
      while len(D)<n:
        r={k:R.choice(F[k]) for k in K}
        if not bad(r):D.append(r)
      x.append(cov(D))
    print('random',n,'mean cov',sum(x)/len(x),'min',min(x),'max',max(x))
