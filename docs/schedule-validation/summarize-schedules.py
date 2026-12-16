from pathlib import Path
import itertools
import json
root=Path(__file__).resolve().parents[2] / 'UNREAL/Saved/ScheduleValidation'
summary=json.loads((root/'summary.json').read_text(encoding='utf8'))
limits=dict(end=300,slack=300,setup=300,setup_count=1,cell_cv=.02,agv_cv=.02)
for name,result in summary.items():
    print(name, 'feasible',result['feasible'],'/',result['count'],'front',len(result['front']))
    roles=result['roles']
    for role,m in roles.items():
        if m: print(role,m['id'],round(m['end']/3600,2),round(m['slack']/60,1),round(m['setup']/60),m['setup_count'],round(m['cell_cv'],3),round(m['agv_cv'],3),round(m['otd']*100,1))
    for (a,x),(b,y) in itertools.combinations(roles.items(),2):
        if x and y:
            if x['id']==y['id']: print('identical',a,b)
            elif x['vehicle_otd']==y['vehicle_otd'] and x['otd']==y['otd'] and all(abs(x[k]-y[k])<=tol for k,tol in limits.items()):
                print('near',a,b)
