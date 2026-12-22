import json,glob,os,shutil
S='/home/user/cello/MES/backend/plan/testdata_v06/development/'
for d in sorted(glob.glob(S+'*')):
  w=json.load(open(d+'/workorder.json'));V=w['vehicles'];s=os.path.basename(d)
  if len(V)>120: continue
  O={}
  for v in V:O.setdefault(v['orderId'],[]).append(v)
  ids=list(O)
  # 0 원래, C 차종별 뭉침(차종 첫 등장순), L 늦은 납기가 앞(긴급 주문이 뒤)
  first={};[first.setdefault(O[i][0]['model'],k) for k,i in enumerate(ids)]
  for tag,L in(('0',ids),('C',sorted(ids,key=lambda i:first[O[i][0]['model']])),('L',sorted(ids,key=lambda i:O[i][0].get('dueAt',''),reverse=True))):
    q=[dict(v) for i in L for v in O[i]]
    for i,v in enumerate(q,1):v['releaseSeq']=i
    t=f'/tmp/probe/{s}__{tag}';os.makedirs(t,exist_ok=True);shutil.copy(d+'/layout.json',t);json.dump(dict(w,vehicles=q),open(t+'/workorder.json','w'))
