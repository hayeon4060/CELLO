import json,os,random,shutil,glob,hashlib
S='/tmp/w/CELLO/MES/backend/plan/testdata_v06/development/'
for d in sorted(glob.glob(S+'*')):
  s=os.path.basename(d); w=json.load(open(d+'/workorder.json')); V=w['vehicles']
  if len(V)>120: continue
  O={}
  for v in V: O.setdefault(v['orderId'],[]).append(v)
  for k in range(11):
    ids=list(O)
    if k: random.Random(int(hashlib.sha256(f'order-probe/{s}/{k}'.encode()).hexdigest()[:12],16)).shuffle(ids)
    q=[dict(v) for i in ids for v in O[i]]
    for i,v in enumerate(q,1): v['releaseSeq']=i
    t=f'/tmp/probe/{s}__{k}'; os.makedirs(t,exist_ok=True); shutil.copy(d+'/layout.json',t); json.dump(dict(w,vehicles=q),open(t+'/workorder.json','w'))
