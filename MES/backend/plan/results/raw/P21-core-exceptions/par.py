import subprocess,json,glob,os
for s in ['MAKESPAN','BALANCE','SETUP','SLACK','FIFO']:
    J=[(round(e['t']),e['kind'],e.get('vehicleId',''),e.get('agvId',''),e.get('cellId','') or '') for e in json.load(open(glob.glob(f'/mnt/project-files/run-diff/unreal-60/*{s}/java-plan*.json')[0]))['events']]
    for m in ['hold','flag','local']:
        o=subprocess.run(['./drive','UNREAL/TestData/common_60','UNREAL/TestData/map_hong_factoryrun',s,m,'0','none','1' if m!='local' else '0','0','0','ev'],capture_output=True,text=True,env=dict(os.environ,NOLOAD='1')).stdout.splitlines()
        U=[tuple([int(p[1])]+p[2:6]) for l in o if len(p:=l.split(','))==7]
        jf=[x for x in J]; d=sum(a!=b for a,b in zip(jf,U))+abs(len(jf)-len(U))
        print(s,m,len(jf),len(U),'다름',d,next(((a,b) for a,b in zip(jf,U) if a!=b),''))
