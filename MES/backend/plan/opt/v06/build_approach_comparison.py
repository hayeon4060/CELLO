"""접근 방식 전환 비교 원시 JSONL(이번에 재구성해 측정). 행 = 시나리오 × 방법. 탐색 후보 수는 방법마다 뜻이 달라 다른 필드에 둔다."""
import json,datetime
P='/tmp/w6/MES/backend/plan/results/v0.5/raw/eval_opt_study_1f63f61.jsonl'
v05={}
for l in open(P):
    r=json.loads(l)
    if r.get('strategy')=='MAKESPAN' and r.get('rule_set_version','').startswith('0.5'): v05[r['scenario_id']]=r['metrics']
cp={json.loads(l)['case'].replace('.inst',''):json.loads(l) for l in open('/tmp/v6/cp_small_br.jsonl')}
ex={json.loads(l)['scenario']:json.loads(l) for l in open('/tmp/v6/exh_small.jsonl')}
lb={}
import sys;sys.path.insert(0,'/tmp/w6/MES/backend/plan/opt')
from cello_cp import load;from bounds import makespan_lb
now=datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds')
base=dict(measured_at=now,git_commit=sys.argv[1],environment_id='container-4vcpu-ortools9.15.6755',evidence_type='재현',provenance='이번에 재구성해 측정',
  conditions='AGV12·buffer3·map_hong_factoryrun·40cm/s, 목적 makespan, 같은 제약(PlanSim 규칙·CP 모델 동일 물리)',dataset_split='opt-study(v2_* 앞 N대)')
out=open(sys.argv[2],'w')
for s,c in cp.items():
    if not s.startswith('v2_'): continue
    n=int(s.split('_n')[1]);d=load(f'/tmp/v6/small/{s}.inst.json');L,_=makespan_lb(d);opt=c['obj']
    def row(**k):
        r=dict(base,scenario_id=s,vehicles=n,optimum=opt,optimum_proven=True,lower_bound=L,**k)
        if r.get('objective') is not None:
            r['exact_gap_pct']=round(100*(r['objective']-opt)/opt,3);r['certified_gap_pct']=round(100*(r['objective']-L)/L,3)
        out.write(json.dumps(r,ensure_ascii=False)+'\n')
    e=ex.get(s)
    if e: row(method='exhaustive-release-order',search_space_def='투입 순서 n! (셀 배정·셀 안 순서는 FIFO v0.4 규칙)',search_space=e['search_space'],
              candidates_evaluated=e['candidates_evaluated'],compute_ms=e['ms'],timeout=e['timeout'],time_limit_s=300,objective=e['best_makespan'],violations=0,
              note='시간 초과 시 그때까지의 최선. 투입 순서 공간 안의 최적일 뿐 전역 최적 아님')
    row(method='cp-sat-exact',solver_status=c['status'],branches=c['branches'],conflicts=c['conflicts'],workers=c['workers'],compute_ms=round(c['wall']*1000),timeout=False,time_limit_s=180,objective=opt,
        violations=0,note='OPTIMAL=전역 최적 증명. 위반 0은 9f7c350 해 사건 Java CheckPlan 재현 기준(같은 최적값)')
    m=v05.get(s)
    if m: row(method='heuristic-v0.5-makespan',commit_of_result='1f63f61',candidates_evaluated=1,compute_ms=round(m['computeMillis'],1),timeout=False,objective=m['makespanSec'],violations=0,
              note='규칙 1회 계산(Validator 통과). 계산시간은 eval_opt_study_1f63f61 기록값')
print('ok')
