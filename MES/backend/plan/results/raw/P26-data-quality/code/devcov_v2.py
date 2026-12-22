import sys,json,itertools
sys.dont_write_bytecode=True
sys.path.insert(0,__file__.rsplit('/',1)[0])
import design_v2 as d
src=open('/tmp/w/CELLO/MES/backend/plan/results/raw/P26-data-quality/code/devcov.py').read().split("def cov")[0].replace("'FINAL 부하'","'FINAL 부하 높음'")
ns={};exec(src,ns);m,lv=ns['m'],ns['lv']
def cov(S): return sum(len({(r[a],r[b]) for r in S if r[a] in d.F[a] and r[b] in d.F[b] and (a,r[a],b,r[b]) not in d.BAD}) for a,b in d.P)
A=m.sets();X=json.load(open('/tmp/w/CELLO/MES/backend/plan/results/raw/P26-data-quality/dev_design_v2_32.json'))
print(d.pairs,'dev',cov([lv(c) for c in A['development'].values()]),'val',cov([lv(c) for c in A['validation'].values()]),'d01-12',cov([lv(c) for k,c in A['development'].items() if k[:3] in ['d%02d'%i for i in range(1,13)]]),'new32',cov(X),sum(map(d.bad,X)))
