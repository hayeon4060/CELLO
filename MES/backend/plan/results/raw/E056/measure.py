import re,sys,glob
from datetime import datetime
def t(s): return datetime.strptime(s,'%H.%M.%S:%f') if '.' in s[:3] else datetime.strptime(s,'%H:%M:%S.%f')
def U(l):
    m=re.match(r'\[2026\.12\.23-(\d\d)\.(\d\d)\.(\d\d):(\d{3})\]',l)
    if m: h,mi,s,ms=map(int,m.groups()); return (h+9)*3600+mi*60+s+ms/1000
def K(s): h,m,x=s.split(':'); return int(h)*3600+int(m)*60+float(x)
for tl,ul in [('timeline_A_feed.txt','unreal_A_feed_1.log'),('timeline_A_feed2.txt','unreal_A_feed_2.log'),('timeline_B_poll.txt','unreal_B_poll_1.log'),('timeline_B_poll2.txt','unreal_B_poll_2.log'),('timeline_A0_default403.txt','unreal_A0_default403.log')]:
    L=open(ul,encoding='utf-8-sig',errors='replace').read().splitlines()
    ev=[(U(l),l.split(']',2)[-1]) for l in L if U(l)]
    print('==',ul,'알림',sum('알림 받음' in x for _,x in ev),'끊',sum('끊겼' in x for _,x in ev),'403',sum('403' in x for _,x in ev),'LoadMap',[round(float(m.group(1)),2) for _,x in ev for m in [re.search(r'Took ([\d.]+) seconds to LoadMap',x)] if m])
    prev=None
    for l in open(tl,encoding='utf-8-sig'):
        m=re.match(r'(\S+) ▶ (\w+): .*(R-\d+-\d+)',l)
        if not m: continue
        p=K(m[1]); r=m[3]
        f=lambda pat:next((a for a,x in ev if a>p-1 and re.search(pat,x)),None)
        s=lambda a:'-' if a is None else f'{a-p:.2f}'
        print(m[2],r,'받음',s(f(f'실행 {r}를')),'LoadMap시작',s(next((a for a,x in ev if p-1<a<p+8 and 'LogLoad: LoadMap:' in x),None)),'로드끝',s(next((a for a,x in ev if p-1<a<p+8 and 'to LoadMap' in x),None)),'계획',s(f(f'생산계획.*{r}')),'코어',s(f(f'실행 코어.*{r}')),'보고',s(f(f'{r}: 시작을')))
