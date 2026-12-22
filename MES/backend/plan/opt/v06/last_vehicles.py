import sys,json
import os;sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
from cello_cp import load,parse_events
from bounds import head_tail
inst,ev=sys.argv[1],sys.argv[2]
d=load(inst);V=d['vehicles'];S=parse_events(d,ev)
end=lambda k:S[k,len(V[k]['flow'])-1]['we']
cmax=max(end(k) for k in range(len(V)))
t=[c['type'] if 'type' in c else c['id'][:3] for c in d['cells']]
out=[]
# last 3 vehicles on MRG overall by work end
mrg=[(S[k,s]['we'],k,s) for (k,s),o in S.items() if d['cells'][o['cell']]['id'].startswith('MRG')]
mrg.sort()
for we,k,s in mrg[-4:]:
    h,tl,_=head_tail(d,k)
    out.append(f"v{k} {V[k]['model']} {d['cells'][S[k,s]['cell']]['id']} we{int(we)} static_tail{int(tl[s])} actual{int(end(k)-we)} fin{int(end(k))}")
# vehicle attaining cmax
kk=max(range(len(V)),key=end);s=[i for i,f in enumerate(V[kk]['flow']) if f==d['cells'][0]['type']] if False else None
crit=[k for k in range(len(V)) if end(k)==cmax]
print(ev.split('/')[-1].split('__')[0], 'cmax',int(cmax),'crit',[(k,V[k]['model']) for k in crit]);print('  '+'\n  '.join(out))
