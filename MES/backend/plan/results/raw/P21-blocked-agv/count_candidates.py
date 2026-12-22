"""꺾는 지점 앞 정지 후보 세기. 길과 대기 기록으로 '통로 북행 차선에서 꺾을 때 바로 앞 대기 칸(W2)이 차 있었나'를 본다.
실적에는 AGV 위치가 없어 실제 정지 여부가 아니라 후보다. 손실은 셀 작업구간에서 정상 진입 24초를 뺀 값이다."""
import json,glob,csv
B='/mnt/project-files/run-diff/unreal-60/'
# (출발 셀, 꺾는 지점, 바로 앞 셀): 꺾는 지점과 W2 사이 450cm인 곳만 해당
FRONT={'V1N-4000':'MRG-02','V2N-4000':'FLEX-03','V3N-4000':'FINAL-02','V4N-4000':'INSP-02','V1N-1200':'MRG-01','V2N-1200':'FLEX-01','V3N-1200':'FINAL-01','V4N-1200':'INSP-01','V2N-2600':'FLEX-02'}
rows=[]
for d in sorted(glob.glob(B+'R-*')):
    E=[e for b in sorted(json.load(open(glob.glob(d+'/actuals_*.json')[0])),key=lambda b:b['seq']) for e in b['events']]
    V={}
    for e in E:
        k=e['kind']; c=e.get('vehicleId')
        if k=='agv.depart': cur=dict(car=c,agv=e['agvId'],fr=e['from'],to=e['cellId'],dep=e['t'],route=e['route'].split('>')); V.setdefault(c,[]).append(cur)
        elif c in V:
            v=V[c][-1]
            if k=='agv.arrive': v['arr']=e['t']
            elif k=='vehicle.setup': v['start']=e['t']; v['su']=e['durationSec']
            elif k=='vehicle.cellIn': v.setdefault('start',e['t']); v['in']=e['t']; v['std']=e['durationSec']
            elif k=='vehicle.cellOut': v['out']=e['t']; v['extra']=e['t']-v['in']-v['std']-24
    A=[v for x in V.values() for v in x]
    tot=cand=0; got=[]
    for v in A:
        if v['fr']=='IN' or len(v['route'])<3: continue
        n=v['route'][1]
        if n not in FRONT or FRONT[n]==v['to']: continue
        tot+=1
        reach=v['dep']+(1125-170)/40    # 꺾는 지점 170cm 앞에 닿는 시각(가속 무시)
        # 그때 앞 셀에서 기다리던 차(도착 기록 뒤, 셀에 들어가기 전)
        w=[u for u in A if u['to']==FRONT[n] and u is not v and u['arr']<=reach<u['start']]
        if not w: continue
        cand+=1; end=min(u['start'] for u in w); last=max(u['start'] for u in w)
        got.append(dict(run=d.split('/')[-1],vehicle=v['car'],agv=v['agv'],route=v['fr']+'>'+v['to'],corner=n,reach=round(reach),waiting=len(w),front_enter=end,front_wait_sec=round(end-reach),core_start=v['start'],after_front_enter=v['out']-v['std']-v.get('su',0)-24-end,extra_sec=v['extra']))
    rows+=got
    print(d.split('-')[-1],'해당 길',tot,'후보',cand,'진입 외 60초 넘게 늦음',[(g['route'],g['vehicle'][-6:],g['agv'],g['reach'],g['front_enter'],g['core_start'],g['after_front_enter'],g['extra_sec']) for g in got if g['extra_sec']>60])
    for g in got: print('     ',g['route'],g['vehicle'][-6:],'reach',g['reach'],'front',g['front_enter'],'nwait',g['waiting'],'core',g['core_start'],'after',g['after_front_enter'],'extra',g['extra_sec'])
with open(B+'setup-blocked-agv/candidates.csv','w',newline='') as f:
    w=csv.DictWriter(f,rows[0].keys()); w.writeheader(); w.writerows(rows)
