import json,csv,hashlib,statistics as st,collections,sys,glob
sys.path.insert(0,'/tmp/eval/MES/backend/plan/opt/exact');from verify_schedule import verify
L=lambda p:[json.loads(x) for x in open(p)]
E='/mnt/project-files/orders-v1/holdout-only/eval-0a33e1d6/exact'
ev={j['scenario_id']:j for j in L('eval.jsonl')};lb={j['case']:j for j in L('lb.jsonl')}
D={j['scenario_id']:j for j in L(E+'/exact_D.jsonl')};Mx={j.get('scenario_id',j.get('case')):j for j in L(E+'/exact_M.jsonl')}
ver=collections.Counter()
for v in L('verify.jsonl'):ver[v['case']]+=v['errors']+(not v['makespan_ok'])
for k,x in D.items():
    w=open(f'/tmp/hold60/holdout/{k}/workorder.json','rb').read();assert hashlib.sha256(w).hexdigest()==x['workorder_sha256'],k
    v5=ev[k]['v05'];assert (v5['makespanSec'],v5['lateCount'],v5['totalTardinessSec'])==(x['v05_makespan_sec'],x['v05_late_count'],x['v05_total_tardiness_sec']),('v05',k)
    f=glob.glob(f'{E}/events/*{k}*D*')+glob.glob(f'{E}/events/{k}*')
    d=json.load(open(f'inst/{k}.json'));j=json.load(open(f[0]));r=verify(d,j['events'] if isinstance(j,dict) else j);assert not r['errors'] and r['makespan']==x['best_sec'],(k,f[0],r['makespan'],x['best_sec'],len(r['errors']))
rows=[]
for k in sorted(ev):
    j=ev[k];a,b,f=j['v07'],j['v05'],j['fifo'];sp=json.load(open(f'/tmp/hold60/holdout/{k}/spec.json'));lv=sp['levels'];n=a['vehicles'];low=lb[k]['lb']
    assert low<=a['makespanSec'] and (k not in D or low<=D[k]['best_sec']<=a['makespanSec']),('bound',k)
    if k in D and D[k]['optimal']:ref,kind=D[k]['best_sec'],'Exact(OPTIMAL)'
    elif low==a['makespanSec']:ref,kind=low,'Exact(하한=해)'
    else:ref,kind=low,'하한'
    gap=(a['makespanSec']-ref)/ref*100
    safe=a['lateCount']<=b['lateCount'] and a['totalTardinessSec']<=b['totalTardinessSec']
    ok_v=a['violations']==0 and a['completed']==n and ver[k]==0
    lim=15000 if n>60 else 5000
    rows.append(dict(scenario=k,size=n,**{x:lv[x] for x in('mix','option','relation','batch','due','order')},reference=ref,referenceType=kind,lowerBound=low,fifo=f['makespanSec'],v05=b['makespanSec'],v07=a['makespanSec'],gapPct=gap,
      gapOk=gap<3,problemM=Mx[k]['best_sec'] if k in Mx and 'best_sec' in Mx[k] else '',fifoGainPct=(f['makespanSec']-a['makespanSec'])/f['makespanSec']*100,
      fifoUph=f['uph'],v07Uph=a['uph'],fifoSetup=f['setupCount'],v07Setup=a['setupCount'],fifoLate=f['lateCount'],v05Late=b['lateCount'],v07Late=a['lateCount'],fifoTardSec=f['totalTardinessSec'],v05TardSec=b['totalTardinessSec'],v07TardSec=a['totalTardinessSec'],
      dueProtected=safe,violations=a['violations'],completed=a['completed'],verifierOk=ver[k]==0,v07Ms=a['msWarmMedian5'],v05Ms=b['msWarmMedian5'],timeOk=a['msWarmMedian5']<=lim,used=j['v07_used'],pass_=gap<3 and safe and ok_v and a['msWarmMedian5']<=lim))
with open('judgement.csv','w',encoding='utf-8-sig',newline='') as o:
    w=csv.DictWriter(o,list(rows[0]),lineterminator='\n');w.writeheader();w.writerows(rows)
def S(q):
    g=[r['gapPct'] for r in q]
    return dict(n=len(q),mean=round(st.mean(g),2),med=round(st.median(g),2),max=round(max(g),2),u1=sum(x<1 for x in g),u2=sum(x<=2 for x in g),u3=sum(x<3 for x in g),fifo=round(st.mean(r['fifoGainPct'] for r in q),2),worse=sum(r['v07']>r['fifo'] for r in q),passed=sum(r['pass_'] for r in q))
print('ALL',S(rows))
for key in('size','due','order','mix','referenceType'):
    for v in sorted({r[key] for r in rows},key=str):print(key,v,S([r for r in rows if r[key]==v]))
print('due prot fail',[r['scenario'] for r in rows if not r['dueProtected']],'viol',sum(r['violations'] for r in rows),'ver',sum(not r['verifierOk'] for r in rows),'incomplete',sum(r['completed']!=r['size'] for r in rows))
for s in(10,30,60,120):
    q=[r for r in rows if r['size']==s];print(s,'ms max',max(r['v07Ms'] for r in q),'med',st.median(r['v07Ms'] for r in q),'>2s',sum(r['v07Ms']>2000 for r in q),'timefail',sum(not r['timeOk'] for r in q))
print('v07 vs v05 shorter',sum(r['v07']<r['v05'] for r in rows),'equal',sum(r['v07']==r['v05'] for r in rows),'longer',sum(r['v07']>r['v05'] for r in rows))
print('late FIFO/v05/v07',sum(r['fifoLate'] for r in rows),sum(r['v05Late'] for r in rows),sum(r['v07Late'] for r in rows),'tard h',[round(sum(r[x] for r in rows)/3600,1) for x in('fifoTardSec','v05TardSec','v07TardSec')])
tot=lambda x:sum(r[x] for r in rows);print('total makespan gain',round((tot('fifo')-tot('v07'))/tot('fifo')*100,2),'setup',tot('fifoSetup'),tot('v07Setup'))
print('D-M cost', [(r['scenario'],r['reference']-r['problemM']) for r in rows if r['size']==10])
print('worst',[(r['scenario'],round(r['gapPct'],2),r['referenceType']) for r in sorted(rows,key=lambda r:-r['gapPct'])[:5]])
print('worse than fifo',[(r['scenario'],round(r['fifoGainPct'],2),r['order']) for r in rows if r['v07']>r['fifo']])
