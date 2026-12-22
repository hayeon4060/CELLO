import sys,itertools,collections,importlib.util,json
sp=importlib.util.spec_from_file_location('m','/tmp/w/CELLO/MES/backend/plan/scripts/make_dataset_v06.py');m=importlib.util.module_from_spec(sp);sys.dont_write_bytecode=True;sp.loader.exec_module(m)
F={'규모':['10','30','60','120'],'차종 구성':['균등','공장 비중','한 차종 집중','동력 편중','FINAL 부하'],'옵션 비율':['낮음','기본','높음'],'차종·옵션 관계':['독립','연관'],'주문 묶음':['1대','2~4대','8~12대','1~12대'],'납기':['여유','빠듯','초과','긴급 집중'],'입력 순서':['무작위','차종별 뭉침','긴급 주문이 뒤']}
M={'base':'공장 비중','uniform':'균등','hev':'동력 편중','ev':'동력 편중','skew':'한 차종 집중','final':'FINAL 부하'}
O={'none':'낮음','base':'기본','high':'높음'};B={'single':'1대','small':'2~4대','large':'8~12대','wide':'1~12대'};D={'loose':'여유','tight':'빠듯','over':'초과','mixed':'긴급 집중'}
def lv(c):return {'규모':str(c['n']),'차종 구성':M.get(c['mix']),'옵션 비율':O.get(c['opt']),'차종·옵션 관계':'독립','주문 묶음':B[c['batch']],'납기':D.get(c['due']),'입력 순서':'무작위'}
K=list(F)
def cov(S):
  s=0
  for a,b in itertools.combinations(K,2): s+=len({(r[a],r[b]) for r in S if r[a] in F[a] and r[b] in F[b]})
  return s
for nm in('development','validation'):
  X=m.sets()[nm];S=[lv(c) for c in X.values()];print(nm,len(S),'pairs',cov(S),'/265',{k:dict(collections.Counter(r[k] for r in S)) for k in K})
X=[lv(c) for k,c in m.sets()['development'].items() if k[:3] in ['d%02d'%i for i in range(1,13)]];print('d01-12',len(X),cov(X))
S=[lv(c) for c in m.sets()['development'].values()]+json.load(open('/tmp/w/ext/design.json'))['32'];print('dev26+new32',cov(S))
S=[lv(c) for c in m.sets()['development'].values()]
print('levels seen',sum(len({r[k] for r in S if r[k] in F[k]}) for k in K),'/',sum(map(len,F.values())))
