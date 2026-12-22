import sys,json
import os;sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
from cello_cp import load,parse_events
from bounds import makespan_lb,head_tail
inst,ev=sys.argv[1],sys.argv[2]
d=load(inst);V=d['vehicles'];S=parse_events(d,ev)
lb,parts=makespan_lb(d)
end=lambda k:S[k,len(V[k]['flow'])-1]['we']
cmax=max(end(k) for k in range(len(V)))
cs=[c for c,cd in enumerate(d['cells']) if cd['type']=='MRG']
W=0;hs=[];ts=[]
for k,v in enumerate(V):
    s=v['flow'].index('MRG');h,tl,_=head_tail(d,k);hs.append(h[s]);ts.append(tl[s]);W+=v['work'][s]
hmin,tmin=min(hs),min(ts)
lbsu=lb-(hmin+W/2+tmin)
# critical cell: cell whose last-vehicle completion is max
best=None
for c in cs:
    ops=sorted([(o['st'],k,s) for (k,s),o in S.items() if o['cell']==c])
    _,kl,sl=max(ops,key=lambda x:S[x[1],x[2]]['we'])
    fin=end(kl)
    if best is None or fin>best[0]: best=(fin,c,ops,kl,sl)
fin,c,ops,kl,sl=best
first=ops[0][0];work=sum(V[k]['work'][s] for _,k,s in ops);su=sum(S[k,s]['su'] for _,k,s in ops)
we=S[kl,sl]['we'];idle=we-first-work-su
h,tl,_=head_tail(d,kl)
r=dict(case=ev.split('/')[-1].split('__')[0].replace('plan_',''),n=len(V),gap=round((cmax-lb)/lb*100,2),delta=int(cmax-lb),
 head=int(first-hmin),imbalance=int(work-W/2),setup=int(su-lbsu),idle_block=int(idle),tail_choice=int(tl[sl]-tmin),tail_wait=int(fin-we-tl[sl]),post=int(cmax-fin),lbsu=round(lbsu))
print(json.dumps(r))
