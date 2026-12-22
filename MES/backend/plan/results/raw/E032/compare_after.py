"""PR 55 수정 전후 비교. 수정 전 로그·실적 JSON과 수정 뒤 로그(인기 님 17:53)를 같은 방식으로 읽는다.
납기는 검사 완료 순서와 출고 순서를 짝지어 '출고 시각-출고 지연'으로 환산한다. 출고 지연은 수정 전 실적으로 구한다."""
import re,glob,json,datetime as dt,statistics as st
B='/mnt/project-files/run-diff/unreal-60/'
W=json.load(open(B+'work-orders_common60.json')); due={v['vehicleId']:(dt.datetime.fromisoformat(v['dueAt'])-dt.datetime.fromisoformat(W['startAt'])).total_seconds() for v in W['vehicles']}
def read(p):
    L=open(p,encoding='utf-8').read().splitlines()
    ex=[int(m[1]) for x in L if (m:=re.search(r'(\d+)초: \d+번째 차 출고',x))]
    ins=[m[1] for x in L if (m:=re.search(r'작업 끝: INSP-\d+ (\S+)',x))]
    r=next((m for x in L if (m:=re.search(r'마지막 완료 (\d+)초.*셋업 (\d+)회 (\d+)분',x))),None)
    return L,ex,ins,r,sum('초째 기다림' in x for x in L)
for s in ['MAKESPAN','BALANCE','SETUP','SLACK','FIFO']:
    d=glob.glob(B+f'R-*-{s}/')[0]; b=read(glob.glob(d+'unreal_*.log')[0]); a=read(B+f'after-pr55/logs/unreal_after_fix_{s}.log')
    E=[e for x in json.load(open(glob.glob(d+'actuals_*.json')[0])) for e in x['events']]
    comp={e['vehicleId']:e['t'] for e in E if e['kind']=='vehicle.completed'}
    lag=[x-comp[v] for x,v in zip(b[1],b[2])]
    m=st.median(lag)
    real=[due[v]-t for v,t in comp.items()]; est=[due[v]-(x-m) for x,v in zip(a[1],a[2])]
    order=lambda r:[re.search(r'작업 끝: (\S+ \S+)',x)[1] for x in r[0] if '작업 끝' in x]
    print(s,'완료',max(comp.values()),'->',a[3][1],'셋업',sum(e['kind']=='vehicle.setup' for e in E),'->',a[3][2],a[3][3]+'분','| 300초 경고',b[4],'->',a[4],'| 출고지연',m,min(lag),max(lag),'| 지연 대수',sum(x<0 for x in real),'->',sum(x<0 for x in est),'최소 여유',round(min(real)),'->',round(min(est)),'| 작업순서 같음',order(a)==order(b),'정해진-실제 같은 300건',len(order(a)))
