import sys,json
import os;sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
from cello_cp import solve
r,(M,sv)=solve(sys.argv[1],'makespan',limit=float(sys.argv[2]),workers=int(sys.argv[3]))
r.update(case=sys.argv[1].split('/')[-1].replace('.json',''),branches=sv.NumBranches(),conflicts=sv.NumConflicts(),workers=int(sys.argv[3]))
print(json.dumps(r))
