"""공통 60대(v2_due50)의 주문 줄 순서만 바꾼 입력을 만든다. 사용: python3 make_orders_common60.py <v2_due50 폴더> <출력 폴더>"""
import json,os,shutil,sys
s,out=sys.argv[1:3];w=json.load(open(s+'/workorder.json'));V=w['vehicles'];O={}
for v in V:O.setdefault(v['orderId'],[]).append(v)
first={}
for k,i in enumerate(O):first.setdefault(O[i][0]['model'],k)
for t,L in(('0',list(O)),('C',sorted(O,key=lambda i:first[O[i][0]['model']])),('L',sorted(O,key=lambda i:O[i][0].get('dueAt',''),reverse=True))):
    q=[dict(v) for i in L for v in O[i]]
    for i,v in enumerate(q,1):v['releaseSeq']=i
    p=f'{out}/v2_due50__{t}';os.makedirs(p,exist_ok=True);shutil.copy(s+'/layout.json',p);json.dump(dict(w,vehicles=q),open(p+'/workorder.json','w'))
