cd /tmp/cp/gen; X=/tmp/cp/repo/MES/backend/plan/opt; L=$X/v06/cp_due_long.py; G=/tmp/cp/g19/MES/backend/plan/opt/exact/guided.py
A=$(ls inst | sed 's/.json//'); st(){ echo "$(date +%H:%M:%S) $*" >> stage.log; }
st 1; for c in $A; do timeout 180 python3 $X/exact/bound_all.py inst/$c.json kpi/$c.kpi 60 4 lb/$c.json >> lb.log 2>&1 || echo "FAIL $c" >> lb.log; done
job(){ c=$1; p=$2; t=$3; m=$4; [ $p = M ] && k=kpi/$c.kpiM || k=kpi/$c.kpi; python3 $L inst/$c.json ev/$c.MAKESPAN5.json $k $t 2 s/$c.$p $m >> s.log 2>&1 || echo "FAIL $c $p" >> s.log; }; export -f job; export L
S=$(echo "$A" | grep n10); T=$(echo "$A" | grep n30); H=$(echo "$A" | grep n120); X60=$(echo "$A" | grep n60 | grep -vE 'g25|g13|g16')
for c in $S; do python3 -c "
import json;k=json.load(open('kpi/$c.kpi'));k['lateCount']=10;k['totalTardinessSec']=10**8;json.dump(k,open('kpi/$c.kpiM','w'))"; done
st 2; echo "$S" | xargs -P2 -I{} bash -c 'job {} D 300 lean'
st 3; echo "$S" | xargs -P2 -I{} bash -c 'job {} M 300 lean'
st 4; echo "$T" | xargs -P2 -I{} bash -c 'job {} D 600'
st 5; echo "$X60" | xargs -P2 -I{} bash -c 'job {} D 300'
st 6; echo "$H" | xargs -P2 -I{} bash -c 'job {} D 300'
rep(){ c=$1; st "7 $c"; timeout 1200 python3 $G inst/$c.json ev/$c.MAKESPAN5.json kpi/$c.kpi D 900 4 s/$c.guided > s/$c.guided.log 2>&1
 python3 -c "
import json;k=json.load(open('kpi/$c.kpi'));r=json.load(open('s/$c.guided.json'));k['makespanSec']=r['best'];json.dump(k,open('kpi/$c.kpi2','w'));raise SystemExit(r['global_optimal'])" && python3 $L inst/$c.json s/$c.guided.events.json kpi/$c.kpi2 900 4 s/$c.D >> s.log 2>&1; }
for c in g25_n60 g13_n60 g16_n60; do rep $c; done; st end7
