import sys,json
import os;sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
from cello_cp import solve
r,(M,sv)=solve(sys.argv[1],'makespan',limit=float(sys.argv[3]),workers=int(sys.argv[4]),hint=sys.argv[2])
r.update(case=sys.argv[1].split('/')[-1].replace('.inst.json',''),branches=sv.NumBranches(),workers=int(sys.argv[4]),hint='v0.5')
print(json.dumps(r),flush=True)
