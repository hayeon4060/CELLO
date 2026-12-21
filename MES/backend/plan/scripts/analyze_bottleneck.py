import json,subprocess,sys,os,collections
T='../../../UNREAL/TestData'; U='testdata_unseen'; S=sys.argv[1]
scen={'v2_due50':T,'v2_group5':T,'v2_verify3':T,'day100':T,'v2_group10':T,'v2_mixed8':T,'v2_base8':T,'u1_group3':U,'u2_verify3':U,'u3_group2_tight':U,'u4_mixed':U,'u5_hev':U,'u6_vol80':U}
variants=[('FIFO','FIFO',[]),('MAKESPAN기본','MAKESPAN',[]),('MAKESPAN탐색','MAKESPAN',['priority=1','window=12','bnTarget=0','acceptLongest=0']),
 ('SETUP기본','SETUP',[]),('SETUP탐색','SETUP',['campaignMax=4','switchBy=1','acceptSame=0','guardSlackSec=14400'])]
COND=['--agv','12','--buffer','3','--map',T+'/map_hong_factoryrun','--speed','40']
rows=[]
for sc,base in scen.items():
    lay=json.load(open(f'{base}/{sc}/layout.json',encoding='utf-8'))
    ctype={c['cellId']:c['type'] for c in lay['cells']}; ncell=collections.Counter(ctype.values())
    for label,sid,params in variants:
        out=f'{S}/{sc}_{label}'
        cmd=['java','-cp','out','cello.plan.Compare',f'{base}/{sc}']+COND+['--strategies',sid,'--out',out]
        for p in params: cmd+=['--param',p]
        subprocess.run(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=True)
        ev=json.load(open(f'{out}/events_{sid}.json',encoding='utf-8'))['events']
        mk=max(e['t'] for e in ev if e['kind']=='vehicle.completed')
        setup=collections.Counter(); work=collections.Counter(); cin={}; span={}
        for e in ev:
            k=e['kind']
            if k=='vehicle.setup': setup[ctype[e['cellId']]]+=e['durationSec']
            elif k=='vehicle.cellIn':
                cin[(e['vehicleId'],e['cellId'])]=e['t']
                lo,hi=span.get(ctype[e['cellId']],(1e18,0)); span[ctype[e['cellId']]]=(min(lo,e['t']),hi)
            elif k=='vehicle.cellOut':
                t0=cin.pop((e['vehicleId'],e['cellId']),None)
                if t0 is not None:
                    ty=ctype[e['cellId']]; work[ty]+=e['t']-t0
                    lo,hi=span[ty]; span[ty]=(lo,max(hi,e['t']))
        # 병목 = 작업+셋업 시간 ÷ 셀 수 가장 큰 종류 (이 실행 기준)
        load={t:(work[t]+setup[t])/ncell[t] for t in ncell}
        bn=max(load,key=load.get)
        lo,hi=span[bn]; win=(hi-lo)*ncell[bn]
        busy=work[bn]+setup[bn]
        rows.append(dict(sc=sc,v=label,mk=mk/3600,setupAll=sum(setup.values())/60,setupBn=setup[bn]/60,bn=bn,
            bnBusy=busy/ncell[bn]/3600,bnIdle=(win-busy)/ncell[bn]/3600,bnStart=lo/3600,bnEnd=hi/3600))
json.dump(rows,open(S+'/rows.json','w'),ensure_ascii=False)
for sc in scen:
    print('###',sc)
    for r in [x for x in rows if x['sc']==sc]:
        print(f"{r['v']:12s} 완료 {r['mk']:6.2f}h 셋업 {r['setupAll']:5.0f}분(병목 {r['bn']} 안 {r['setupBn']:4.0f}) 병목 셀당 작업+셋업 {r['bnBusy']:5.2f}h 병목 가동구간 {r['bnStart']:5.2f}~{r['bnEnd']:5.2f}h 구간 내 놀음 {r['bnIdle']:5.2f}h/셀")
