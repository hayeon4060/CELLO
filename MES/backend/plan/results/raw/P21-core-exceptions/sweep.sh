D=UNREAL/TestData/common_60; M=UNREAL/TestData/map_hong_factoryrun
for j in none dep fix; do for x in "hold 1" "hold 0" "flag 1" "local 0" "hold+entry 1" "flag+entry 1" "local+entry 0"; do set -- $x; for s in MAKESPAN BALANCE SETUP SLACK FIFO; do for e in 20 21 22 23 24 25 26 27 28; do ./drive $D $M $s $1 $e $j $2 0; done; done | python3 -c "
import sys,re,statistics as t
L=sys.stdin.read().splitlines();o=[]
g=lambda k,l:int(re.search(k+r' (-?\d+)',l)[1])
for s in ['MAKESPAN','BALANCE','SETUP','SLACK','FIFO']:
    l=[x for x in L if x.startswith(s+' ')];n=sum('교착' in x for x in l)
    o.append(f'{s} 교착{n}/9' if n else f'{s} {t.mean(g(\"완료\",x) for x in l):.0f} [{min(g(\"완료\",x) for x in l)}~{max(g(\"완료\",x) for x in l)}] 셋업{t.mean(g(\"셋업\",x) for x in l):.1f} 지연{max(g(\"지연\",x) for x in l)} 멈춤{t.mean(int(re.search(r\"합 (\d+)\",x)[1]) for x in l):.0f} 오보{sum(g(\"도착오보\",x) for x in l)}')
print('[$j] $x\n   '+'\n   '.join(o))"; done; done
