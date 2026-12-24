import json,os,subprocess,hashlib,glob,sys,time
from multiprocessing import Pool
sys.path.insert(0,'/tmp/cp/repo/MES/backend/plan/opt/exact')
from verify_schedule import verify
G='/tmp/cp/o1/';DS='/tmp/cp/ov1/MES/backend/plan/testdata_orders_v1/development/';P='/tmp/cp/repo/MES/backend/plan/results/exact/orders-v1/'
O='/mnt/project-files/integrated-eval/in/exact/';h=lambda p:hashlib.sha256(open(p,'rb').read()).hexdigest()
CM=subprocess.run(['git','-C','/tmp/cp/repo','rev-parse','HEAD'],capture_output=True,text=True).stdout.strip()
ENV='4 vCPU 클라우드 컨테이너, OR-Tools 9.15.6755'
os.makedirs(P+'events',exist_ok=True);os.makedirs(P+'solver',exist_ok=True)
def chk(a):
    c,e=a;t=subprocess.run(['java','-cp','/tmp/cp/out','cello.plan.CheckPlan',DS+c,e,'--agv','12','--buffer','3','--map','/tmp/cp/repo/UNREAL/TestData/map_hong_factoryrun','--speed','40'],capture_output=True,text=True).stdout
    k=json.loads([l for l in t.splitlines() if l.startswith('{')][-1]);v=verify(json.load(open(G+f'inst/{c}.json')),json.load(open(e))['events']);return a,k,v
def main():
    LB={};rows=[];lbs=[]
    for f in sorted(glob.glob(G+'lb/*.json')):
        r=json.load(open(f));LB[r['case']]=r
    J=[]
    for c in sorted(LB):
        for p in 'DM':
            f=G+f's/{c}.{p}.json';g=G+f's/{c}.guided.json'
            if os.path.exists(f) or (p=='D' and os.path.exists(g)): J.append((c,p,f if os.path.exists(f) else None,g if p=='D' and os.path.exists(g) else None))
    best={}
    ch=[]
    for c,p,f,g in J:
        e=(f or g).replace('.json','.events.json')
        if f and g and json.load(open(g))['best']<=json.load(open(f))['best']: e=g.replace('.json','.events.json')
        ch.append((c,e))
    with Pool(2) as pool: V=pool.map(chk,ch)
    for (c,p,f,g),(_,k,v) in zip(J,V):
        r=json.load(open(f)) if f else None;q=json.load(open(g)) if g else None
        kp=json.load(open(G+f'kpi/{c}.kpi'));K=k['kpi'];L=LB[c]
        b=int(K['makespanSec']);assert b==int(v['makespan']) and K['lateCount']==v['lateCount'] and K['totalTardinessSec']==v['totalTardiness'],c
        cand=[x for x in ((r and r['best']),(q and q['best'])) if x];assert b==min(cand),(c,p,b,cand)
        lb=max([L['lb_'+p]]+([int(r['bound'])] if r else [])+([q['proven_bound']] if q else []));assert lb<=b,(c,p,lb,b)
        if p=='D': assert K['lateCount']<=kp['lateCount'] and K['totalTardinessSec']<=kp['totalTardinessSec'],c
        if r and r['status']=='OPTIMAL' and b>r['lb_comb']: proof='OPTIMAL'
        elif lb==b: proof='해=하한'
        else: proof='없음'
        ini='v0.5 일정';bt=None
        if q:
            t=[x['t'] for x in q['log'] if x['best']==q['best']];tq=t[0];wall=q['wall_s']+(r['wall_s'] if r else 0);lim=1800;wk=4
            bt=tq if (not r or r['best']>=q['best']) else q['wall_s']+min(x['t'] for x in r['solutions'] if x['makespan']==r['best'])
        else:
            wall,lim,wk=r['wall_s'],r['limit_s'],r['workers'];t=[x['t'] for x in r['solutions'] if x['makespan']==r['best']];bt=min(t) if t else None
        if b==int(kp['makespanSec']): bt=0.0
        ep=f'events/{c}.{p}.events.json';e=[y for (x,y),z in zip(ch,J) if z[:2]==(c,p)][0];open(P+ep,'wb').write(open(e,'rb').read())
        for x in (f,g):
            if x: open(P+'solver/'+os.path.basename(x),'wb').write(open(x,'rb').read())
        rows.append(dict(scenario_id=c,dataset_version='orders-v1',input_hash=h(DS+c+'/workorder.json'),method='CP-SAT',strategy='MAKESPAN',problem=p,makespan_sec=b,completed=K['completed'],vehicles=K['vehicles'],late_count=K['lateCount'],total_tardiness_sec=K['totalTardinessSec'],setup_count=K['setupCount'],setup_sec=K['setupTotalSec'],util_spread_pct=round(K['cellUtilSpreadPct'],3),violations=len(k['violations']),verifier_errors=len(v['errors']),commit=CM,environment=ENV,measured_at=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime(os.path.getmtime(f or g))),raw=f'(로컬 exp/exact-engine, 원격 미게시) MES/backend/plan/results/exact/orders-v1/{ep}',solver_status=r['status'] if r else 'guided(전체 모델 실행 안 함)',lower_bound_sec=lb,proof=proof,best_found_sec=bt,wall_sec=round(wall,1),time_limit_sec=lim,workers=wk,initial_solution=ini,v05_makespan_sec=int(kp['makespanSec']),method_detail='병목 중심 탐색 900초 + 전체 모델 900초' if q else '전체 모델'+(' lean' if r['lean'] else '')))
    for c,L in LB.items():
        for p in 'MD': lbs.append(dict(scenario_id=c,dataset_version='orders-v1',input_hash=h(DS+c+'/workorder.json'),method='LB',problem=p,lower_bound_sec=L['lb_'+p],bound_method='조합+셀별 경로+창 완화'+('(허용 지연 대수 포함)' if p=='D' else ''),window_end=L['window_'+p]['end'],wall_sec=L['wall_s'],commit=CM,raw='(로컬 exp/exact-engine, 원격 미게시) MES/backend/plan/results/exact/orders-v1/lb.jsonl'))
    w=lambda p,R:open(p,'w').write(''.join(json.dumps(x,ensure_ascii=False)+'\n' for x in R))
    w(P+'lb.jsonl',[LB[c] for c in sorted(LB)]);w(P+'cp_sat.jsonl',rows)
    os.makedirs(O,exist_ok=True);w(O+'lb_orders_v1.jsonl',lbs);w(O+'cp_sat_orders_v1.jsonl',rows)
    for r in rows: print(r['scenario_id'],r['problem'],r['v05_makespan_sec'],r['makespan_sec'],r['lower_bound_sec'],round(100*(r['makespan_sec']/r['lower_bound_sec']-1),2),r['proof'],r['solver_status'],r['best_found_sec'],r['wall_sec'],r['violations'],r['verifier_errors'])
main()
