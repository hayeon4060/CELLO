# 사용: bash run.sh <단계...>  이미 결과가 있는 것은 건너뛴다
cd /tmp/cp/o1; X=/tmp/cp/repo/MES/backend/plan/opt; export L=$X/v06/cp_due_long.py; G=/tmp/cp/g19/MES/backend/plan/opt/exact/guided.py
A=$(ls inst | sed 's/.json//'); st(){ echo "$(date +%H:%M:%S) $*" >> stage.log; }
S=$(echo "$A"|grep n10); T="dev12_n30 dev13_n30 dev15_n30"; R="dev23_n60 dev25_n60 dev49_n60"
lb(){ [ -s lb/$1.json ] || timeout 180 python3 $X/exact/bound_all.py inst/$1.json kpi/$1.kpi 60 4 lb/$1.json >> lb.log 2>&1 || echo "FAIL lb $1" >> s.log; }
job(){ [ -s s/$1.$2.json ] && exit; [ $2 = M ] && k=kpi/$1.kpiM || k=kpi/$1.kpi; python3 $L inst/$1.json ev/$1.MAKESPAN5.json $k $3 $4 s/$1.$2 $5 >> s.log 2>&1 || echo "FAIL $1 $2" >> s.log; }; export -f job
s1(){ for c in $S; do lb $c; done; st 1D; echo "$S"|xargs -P2 -I{} bash -c 'job {} D 300 2 lean'; st 1M; echo "$S"|xargs -P2 -I{} bash -c 'job {} M 300 2 lean'; }
s2(){ for c in $T; do lb $c; st 2 $c; bash -c "job $c D 600 4"; done; }
g(){ lb $1; st 3g $1; [ -s s/$1.guided.json ] || timeout 1200 python3 $G inst/$1.json ev/$1.MAKESPAN5.json kpi/$1.kpi D 900 4 s/$1.guided > s/$1.guided.log 2>&1; }
f(){ st 3f $1; [ -s s/$1.D.json ] || { python3 -c "
import json;k=json.load(open('kpi/$1.kpi'));r=json.load(open('s/$1.guided.json'));k['makespanSec']=r['best'];json.dump(k,open('kpi/$1.kpi2','w'));raise SystemExit(r['global_optimal'])" && python3 $L inst/$1.json s/$1.guided.events.json kpi/$1.kpi2 900 4 s/$1.D >> s.log 2>&1; }; }
s4(){ for c in $A; do lb $c; done; }
"$@"; st "end $*"
