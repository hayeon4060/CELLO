"""끝부분 재최적화(LNS 1회): 시각 cut 전에 시작한 공정은 v0.5 값으로 고정, 나머지는 CP-SAT로 다시 푼다(makespan). 결과 <= v0.5면 개선 여지 = 휴리스틱 손실."""
import sys,json,time
import os;sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
from cello_cp import load,parse_events,Model
from ortools.sat.python import cp_model
inst,ev,back,limit=sys.argv[1],sys.argv[2],int(sys.argv[3]),float(sys.argv[4])
d=load(inst);V=d['vehicles'];S=parse_events(d,ev)
cmax=int(max(S[k,len(V[k]['flow'])-1]['we'] for k in range(len(V))))
lastmrg=max(o['we'] for (k,s),o in S.items() if d['cells'][o['cell']]['type']=='MRG')
cut=lastmrg-back
M=Model(d,H=cmax);M.objective('makespan')
m=M.m;nfix=0
for (k,s),o in S.items():
    fix=o['dep']<cut
    nfix+=fix
    for c in range(len(d['cells'])):
        if (k,s,c) in M.x:
            val=1 if c==o['cell'] else 0
            (m.Add(M.x[k,s,c]==val) if fix else m.AddHint(M.x[k,s,c],val))
    for var,key in ((M.dep,'dep'),(M.st,'st'),(M.su,'su')):
        (m.Add(var[k,s]==int(round(o[key]))) if fix else m.AddHint(var[k,s],int(round(o[key]))))
sv=cp_model.CpSolver();sv.parameters.max_time_in_seconds=limit;sv.parameters.num_workers=4
t0=time.time();st=sv.Solve(m)
print(json.dumps(dict(case=inst.split('/')[-1],v05=cmax,cut=int(cut),free_ops=len(S)-nfix,status=sv.StatusName(st),obj=sv.ObjectiveValue() if st in(2,4) else None,bound=sv.BestObjectiveBound(),wall=round(time.time()-t0,1))))
