import re
def runs(f):
    d={};c=None;k=0
    for l in open(f,encoding='utf-8-sig',errors='replace'):
        m=re.search(r'실행 코어: 전략 (\w+), .*계획 (R-\S+)',l)
        if m: k+=1;c=(m[1],m[2]);d[c]=[]
        m=re.search(r'(\d+)초: (\d+)번째 차 출고',l)
        if m and c:d[c].append((int(m[2]),int(m[1])))
        
    return d
R={f:runs(f) for f in ['unreal_A_feed_1.log','unreal_A_feed_2.log','unreal_B_poll_1.log']}
ref={}
for f,d in R.items():
    for (s,r),v in d.items():
        ok=[n for n,_ in v]==list(range(1,len(v)+1))
        base=ref.setdefault(s,(f,r,v))
        n=min(len(v),len(base[2])); df=[abs(a[1]-b[1]) for a,b in zip(v,base[2])]
        print(f,s,r,'출고',len(v),'1번부터',ok,'마지막',v[-1] if v else None,'기준',base[1],'최대차',max(df,default=None),'다른 차 수',sum(x>0 for x in df),'/',n)
