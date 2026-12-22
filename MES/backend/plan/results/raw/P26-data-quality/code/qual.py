import csv,json,os,collections,math,statistics as st,datetime,itertools,subprocess
R='/tmp/w/CELLO/';D=list(csv.DictReader(open(R+'MES/backend/plan/results/dataset_master.csv')))
an=json.load(open('/tmp/w/ext/an.json')); 
fifo={}
for r in csv.DictReader(open(R+'MES/backend/plan/results/experiment_master.csv')):
  if r['engine']=='Java' and r['strategy']=='FIFO' and r['metric_id']=='makespan_sec' and r['config_id'].endswith('default/std12'): fifo[r['input_hash']]=float(r['metric_value'])
S=[]
for d in D:
  p=R+d['path'];n=int(d['vehicle_count'])
  if n<10 or d['usage_status']=='단위 시험용' or not os.path.exists(p+'/workorder.json'): continue
  w=json.load(open(p+'/workorder.json'));L={**json.load(open(R+'UNREAL/TestData/mixmap/layout.json')),**json.load(open(p+'/layout.json'))};V=w['vehicles'];e=[]
  O=collections.OrderedDict()
  for v in V:
    if v['model'] not in 'ABCDEFGH':e.append('model')
    if not set(v.get('options',[]))<={'ADAS','SUNROOF','SEAT'}:e.append('option')
    O.setdefault(v.get('orderId'),[]).append(v)
  if len({v['vehicleId'] for v in V})!=n:e.append('id')
  if sorted(v['releaseSeq'] for v in V)!=list(range(1,n+1)):e.append('seq')
  for o,x in O.items():
    if o and len({(v['model'],tuple(sorted(v.get('options',[]))),v.get('dueAt')) for v in x})>1:e.append('mixed order')
  t0=datetime.datetime.fromisoformat(w['startAt']);due=[(datetime.datetime.fromisoformat(v['dueAt'])-t0).total_seconds() for v in V if v.get('dueAt')]
  mn=lambda v:60*sum(L['models'][v['model']]['workMin'].values())+60*sum(sum(L['optionAddMin'][o].values()) for o in v.get('options',[]))
  imp=sum(1 for v in V if v.get('dueAt') and (datetime.datetime.fromisoformat(v['dueAt'])-t0).total_seconds()<mn(v))
  F=fifo.get(d['input_hash']);loose=sum(x>=F for x in due)/n if F and due else None
  cl=collections.Counter((v['model'],tuple(sorted(v.get('options',[])))) for v in V)
  seq=[v['model'] for v in V]; ch=sum(a!=b for a,b in zip(seq,seq[1:]))/(n-1)
  # 입력 순서와 납기의 순위상관(스피어만, 주문 단위)
  od=[x[0] for x in O.values()];rho=None
  if due and len(od)>2 and len({v.get('dueAt') for v in od})>1:
    y=[v['dueAt'] for v in od];rk=lambda z:[ (sum(b<a for b in z)+sum(b==a for b in z)/2) for a in z]
    a,b=rk(list(range(len(y)))),rk(y);ma,mb=st.mean(a),st.mean(b);rho=sum((i-ma)*(j-mb) for i,j in zip(a,b))/math.sqrt(sum((i-ma)**2 for i in a)*sum((j-mb)**2 for j in b))
  S.append(dict(id=d['dataset_id'],set='v06-'+d['split'] if 'v06' in d['path'] else 'legacy',n=n,err=e,layout=json.dumps([L['models'],L['optionAddMin'],L['setupRules']],sort_keys=True) if 'setupRules' in L else '',nodue=n-len(due),imp=imp,loose=loose,top=max(cl.values())/n,cls60=len(cl),ch=ch,rho=rho,og=d['order_group'],mg=d['mix_group'],seed=d['generation_seed'],gen=d['generator'],bott=d['bottleneck'],press=float(d['due_pressure'] or 'nan'),orders=len(od),setcell=len(L['cells'])))
json.dump(S,open('/tmp/w/ext/qual.json','w'))
for g in('legacy','v06-development','v06-validation','v06-stress'):
  X=[s for s in S if s['set']==g];U={s['og']:s for s in X}.values()
  print('##',g,len(X),'errors',sum(bool(s['err']) for s in X),collections.Counter(k for s in X for k in set(s['err'])),'layout variants',len({s['layout'] for s in X}),'order groups',len(U),'mix groups',len({s['mg'] for s in X}))
  print('  no seed',sum(not s['seed'] for s in X),'bottleneck',collections.Counter(s['bott'] for s in X))
  Z=[s for s in X if s['n']>=60];dd=[s for s in Z if s['nodue']<s['n']]
  l=[s['loose'] for s in dd if s['loose'] is not None]
  print('  60+:',len(Z),'no due sets',len(Z)-len(dd),'impossible veh',sum(s['imp'] for s in dd),'/',sum(s['n']-s['nodue'] for s in dd),'nonbinding share med',round(st.median(l),2) if l else None,'max',max(l) if l else None,'top>50%',sum(s['top']>.5 for s in Z),'top med',round(st.median(s['top'] for s in Z),3))
  print('  rho(order,due) mean',round(st.mean(s['rho'] for s in dd if s['rho'] is not None),2),'change rate med',round(st.median(s['ch'] for s in Z),2),'press>1',sum(s['press']>1 for s in dd))
