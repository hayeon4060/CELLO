"""사용: python3 analyze.py <실행 폴더>. 폴더의 로그와 Java 예측을 비교한다. 작업 끝 시각은 출고 시각으로 환산한 값."""
import re,json,glob,sys,csv,collections,statistics as st,bisect
D=sys.argv[1].rstrip('/')+'/'
L=open(glob.glob(D+'unreal_*.log')[0],encoding='utf-8').read().splitlines()
def wall(s):
    g=list(map(int,re.match(r'\[\d+\.\d+\.\d+-(\d+)\.(\d+)\.(\d+):(\d+)\]',s).groups())); return g[0]*3600+g[1]*60+g[2]+g[3]/1000
W=[];X=[];H=[]
for i,s in enumerate(L):
    t=wall(s)
    if m:=re.search(r'작업 끝: (\S+) (\S+) 정해진 ([\d.]+)초, 실제 ([\d.]+)초',s): W.append((t,m[1],m[2],float(m[3]),float(m[4])))
    if m:=re.search(r'(\d+)초: (\d+)번째 차 출고',s): X.append((t,int(m[1])))
    if m:=re.search(r'코어가 (\d+)초째 기다림: (\S+) (\S+) (\S*) ?예정 (\d+) \|(.*)',s): H.append((t,int(m[1]),m[2],m[3],m[4],int(m[5]),m[6]))
wx=[x[0] for x in X];xx=[x[1] for x in X]
def interp(t,a,b):
    k=min(max(bisect.bisect(a,t),1),len(a)-1); return b[k-1]+(b[k]-b[k-1])*(t-a[k-1])/(a[k]-a[k-1])
rate=st.linear_regression(wx,xx).slope
def sim(t):
    if t<=wx[0]: return xx[0]-rate*(wx[0]-t)
    return interp(t,wx,xx)
loo=[abs(interp(wx[i],wx[:i]+wx[i+1:],xx[:i]+xx[i+1:])-xx[i]) for i in range(1,len(wx)-1)]
P=json.load(open(D+'java-plan-events_E018_v0.5.json'))['events']
pv={};cur={};due={}
for e in P:
    v=e.get('vehicleId');k=e['kind']
    if k=='agv.depart': c=e.get('to') or e['cellId'];cur[v]=pv[(v,c.split('-')[0])]=dict(car=v,cell=c,depart=e['t'],setup=None,sd=0)
    elif k=='agv.arrive': cur[v]['arrive']=e['t']
    elif k=='vehicle.setup': cur[v]['setup']=e['t'];cur[v]['sd']=e['durationSec']
    elif k=='vehicle.cellIn': cur[v]['in']=e['t'];cur[v]['dur']=e['durationSec']
    elif k=='vehicle.cellOut': cur[v]['out']=e['t']
    elif k=='vehicle.completed': cur[v]['comp']=e['t'];due[v]=e.get('dueSec')
A={(w[2],w[1].split('-')[0]):dict(car=w[2],cell=w[1],end=sim(w[0]),std=w[3],work=w[4]) for w in W}
mk=max(v.get('comp',0) for v in pv.values()); amk=int(re.search(r'끝 시각 (\d+)초','\n'.join(L))[1])
cells=sorted({v['cell'] for v in pv.values()}|{a['cell'] for a in A.values()})
def seqs(d,key): 
    o=collections.defaultdict(list)
    for x in sorted(d.values(),key=key): o[x['cell']].append(x['car'])
    return o
SP=seqs(pv,lambda x:x['in']);SA=seqs(A,lambda x:x['end'])
MODEL={v['vehicleId']:v['model'] for v in json.load(open('/mnt/project-files/run-diff/unreal-60/work-orders_common60.json'))['vehicles']}
TAB={}
for f in glob.glob('/mnt/project-files/run-diff/unreal-60/*/java-plan*.json'):
    lastm={};c_of={}
    for e in json.load(open(f))['events']:
        if e['kind']=='vehicle.setup':
            k=(e['cellId'].split('-')[0],e['fromModel'],e['toModel']); assert TAB.setdefault(k,e['durationSec'])==e['durationSec']
        if e['kind']=='vehicle.cellIn':
            c=e['cellId'];m=MODEL[e['vehicleId']];p=lastm.get(c)
            if p and p!=m and not c.startswith(('TRIM','FINAL','INSP')): assert (c.split('-')[0],p,m) in TAB,(c,p,m)
            lastm[c]=m
def setups(S):
    o={}
    for c,cs in S.items():
        p=None
        for v in cs:
            m=MODEL[v]
            if p and p!=m: 
                d=TAB.get((c.split('-')[0],p,m))
                if d: o[(v,c.split('-')[0])]=d
                elif c.startswith('FLEX'): o[(v,'FLEX')]=360.0  # 예측에 없던 차종 쌍. FLEX 교체는 예측 117건 모두 360초
                elif c.startswith('MRG'): raise SystemExit(f'셋업표에 없음 {c} {p} {m}')
            p=m
    return o
sp=setups(SP);sa=setups(SA)
assert sum(sp.values())==sum(x['sd'] for x in pv.values()),(sum(sp.values()),len(sp))
print('###',D.split('-')[-1],'setups plan',len(sp),sum(sp.values()),'actual(derived)',len(sa),sum(sa.values()),{t:(sum(v for k,v in sp.items() if k[1]==t),sum(v for k,v in sa.items() if k[1]==t)) for t in('MRG','FLEX')})
last_a=max(a['end'] for a in A.values())
for c in ['MRG-01','MRG-02']:
    def dec(S,get,su):
        r=dict(first=0,work=0,setup=0,idle=0);prev=None;big=[]
        for v in S[c]:
            en,wk=get(v);s=su.get((v,'MRG'),0);st0=en-wk-s
            if prev is None: r['first']=st0
            else:
                r['idle']+=st0-prev
                big.append((round(prev),v[-6:],round(st0-prev),s))
            r['work']+=wk;r['setup']+=s;prev=en
        r['last']=prev;return r,big
    a,ab=dec(SA,lambda v:(A[(v,'MRG')]['end'],A[(v,'MRG')]['work']),sa)
    p,_=dec(SP,lambda v:(pv[(v,'MRG')]['out'],pv[(v,'MRG')]['dur']),sp)
    ex=[x for x in ab if x[2]>60]
    print(c,'delta',{k:round(a[k]-p[k]) for k in a},'n',len(SA[c]),'idle>60',ex, 'small mean',round(st.mean([x[2] for x in ab if x[2]<=60]),1))
print('tail java',round(mk-max(pv[k]['out'] for k in pv if k[1]=='MRG')),'unreal',round(last_a-max(a['end'] for k,a in A.items() if k[1]=='MRG')),'last end',round(last_a))
tot=0
for h in H:
    if h[2]=='work':
        end=min((A[k]['end'] for k in A if k[0]==h[4] and A[k]['end']>=sim(h[0])-15),default=0); print('  hold work due',h[5],h[4][-6:],'end',round(end),'late',round(end-h[5]));tot+=end-h[5]
    else: print('  hold move due',h[5],h[4][-6:],h[3],'>=300')

out=dict(runId=re.search(r'R-\d+-\d+',D)[0],strategy=D.rstrip('/').split('-')[-1],ruleSetVersion='0.5.0-draft',timeScale=300,
 log=dict(reportedEndSec=amk,lastExitSec=xx[-1],exits=xx,completedVehicles=len(X),workEnd=[dict(cell=w[1],vehicleId=w[2],stdSec=w[3],actualSec=w[4]) for w in W],holdWarnings=[dict(kind=h[2],agvId=h[3],vehicleId=h[4],dueSec=h[5]) for h in H]),
 derived=dict(convertedLastWorkEndSec=round(last_a),conversionErrMaxSec=round(max(loo),1),setupCount=len(sa),setupTimeSec=sum(sa.values()),tardyVehicles=sum(A[(c,'INSP')]['end']>due[c] for c in due),minSlackSec=round(min(due[c]-A[(c,'INSP')]['end'] for c in due)),cellChangedVisits=sum(pv[k]['cell']!=A[k]['cell'] for k in pv)),
 java=dict(lastWorkEndSec=mk,setupCount=len(sp),setupTimeSec=sum(sp.values()),tardyVehicles=sum(pv[(c,'INSP')]['comp']>due[c] for c in due)))
json.dump(out,open(D+'parsed.json','w'),ensure_ascii=False)
with open(D+'compare_work_end.csv','w',newline='') as f:
    w=csv.writer(f);w.writerow(['vehicleId','process','java_cell','unreal_cell','java_work_end_sec','unreal_work_end_sec_converted','diff_sec','java_setup_sec','unreal_setup_sec_derived','std_work_sec','log_work_sec'])
    for k in sorted(A,key=lambda k:A[k]['end']): w.writerow([*k,pv[k]['cell'],A[k]['cell'],round(pv[k]['out']),round(A[k]['end']),round(A[k]['end']-pv[k]['out']),sp.get(k,0),sa.get(k,0),A[k]['std'],A[k]['work']])
print(out['derived'],'java',out['java'],'exit',xx[-1],'reported',amk)
