"""공통 60대의 Java 예측 사건과 Unreal 실적 사건을 차량과 공정으로 짝지어 시각 차이를 낸다.
사용: python3 process_diff.py  (이 폴더의 plan_events와 actuals를 읽어 process_diff.csv를 쓴다)
양수는 실행이 예측보다 늦다는 뜻이고 단위는 초다. same_position은 셀과 그 셀 안의 순번이 모두 같다는 뜻이다."""
import csv
import gzip
import json
import statistics as st
from pathlib import Path

HERE = Path(__file__).parent
PROC=['TRIM','MRG','FLEX','FINAL','INSP']
def visits(events):
    o={};q={}
    for e in events:
        v=e.get('vehicleId');k=e['kind']
        if k=='agv.depart' and v and (e.get('to') or e.get('cellId')) and '-' in (e.get('to') or e.get('cellId')):
            c=e.get('to') or e['cellId'];p=c.split('-')[0]
            if p in PROC:q=o.setdefault((v,p),{});q['cell']=c;q['depart']=e['t']
        elif k=='agv.arrive' and v:
            p=str(e.get('to') or e.get('cellId') or '').split('-')[0]
            if p in PROC:o.setdefault((v,p),{})['arrive']=e['t']
        elif k in('vehicle.cellIn','vehicle.cellOut'):
            c=e['cellId'];r=o.setdefault((v,c.split('-')[0]),{});r['cell']=c
            r['start' if k.endswith('In') else 'end']=e['t']
        elif k=='vehicle.setup':
            o.setdefault((v,e['cellId'].split('-')[0]),{})['setup']=e['durationSec']
    return o
def order(o):
    c={}
    for (v,p),r in sorted(o.items(),key=lambda x:x[1]['start']):c.setdefault(r['cell'],[]).append(v)
    return {(v,x.split('-')[0]):i for x,l in c.items() for i,v in enumerate(l)}
def main():
    rows=[]
    for path in sorted((HERE/'plan_events').glob('R-*.json.gz')):
        run,strat=path.name[:-8].rsplit('-',1)
        J=visits(json.loads(gzip.decompress(path.read_bytes()))['events'])
        U=visits([e for b in sorted(json.loads((HERE/f'actuals_{run}.json').read_text(encoding='utf-8')),key=lambda b:b['seq']) for e in b['events']])
        assert J.keys()==U.keys() and len(J)==300
        oj,ou=order(J),order(U)
        for k in J:
            a,b=J[k],U[k]
            rows.append(dict(run_id=run,strategy=strat,vehicle=k[0],process=k[1],cell_plan=a['cell'],cell_actual=b['cell'],same_cell=int(a['cell']==b['cell']),same_position=int(a['cell']==b['cell'] and oj[k]==ou[k]),
                start_plan=a['start'],start_actual=b['start'],start_diff=b['start']-a['start'],end_plan=a['end'],end_actual=b['end'],end_diff=b['end']-a['end'],
                occupy_diff=(b['end']-b['start'])-(a['end']-a['start']),setup_plan=a.get('setup',0),setup_actual=b.get('setup',0)))
    for r in rows:
        r.update({k:int(v) for k,v in r.items() if isinstance(v,float) and v==int(v)})
    with open(HERE/'process_diff.csv','w',newline='') as f:
        w=csv.DictWriter(f,rows[0],lineterminator='\n');w.writeheader();w.writerows(rows)
    for s in dict.fromkeys(r['strategy'] for r in rows):
        R=[r for r in rows if r['strategy']==s];print('##',s,R[0]['run_id'],'완료',max(r['end_plan'] for r in R),max(r['end_actual'] for r in R),max(r['end_actual'] for r in R)-max(r['end_plan'] for r in R))
        for p in PROC:
            x=[r for r in R if r['process']==p];e=[r['end_diff'] for r in x];b=[r['start_diff'] for r in x]
            m=[r['end_diff'] for r in x if r['same_position']]
            print(f"{p:5} 완료차 중앙 {st.median(e):7.0f} 최소 {min(e):7.0f} 최대 {max(e):7.0f} |차|중앙 {st.median(map(abs,e)):6.0f} 0초 {sum(v==0 for v in e)} ±60초 {sum(abs(v)<=60 for v in e)} 20분초과 {sum(abs(v)>1200 for v in e)} | 시작 최소 {min(b)} 0초 {sum(v==0 for v in b)} | 같은 셀·순번 {len(m)} 그중 20분초과 {sum(abs(v)>1200 for v in m)} 범위 {min(m) if m else None}~{max(m) if m else None} | 공정 마지막 완료차 {max(r['end_actual'] for r in x)-max(r['end_plan'] for r in x)} 점유차 중앙 {st.median(r['occupy_diff'] for r in x)} 셋업 {sum(r['setup_plan'] for r in x)}→{sum(r['setup_actual'] for r in x)}")
main()
