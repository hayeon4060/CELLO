#!/bin/bash
# 사용: run.sh <시나리오 루트> <결과 폴더>. 시나리오마다 한 번만 실행한다(결과가 있으면 건너뛴다).
unset JAVA_TOOL_OPTIONS
P=/tmp/w/frozen/MES/backend/plan; MAP=/tmp/w/frozen/UNREAL/TestData/map_hong_factoryrun; O=$2; mkdir -p $O/{ev,reg,in,log}
cd $P
for d in $(ls -d $1/*/ | sort -V); do n=$(basename $d)
 [ -s $O/ev/$n.jsonl ] && continue
 echo "$(date -u +%FT%TZ) $n load $(cut -d' ' -f1 /proc/loadavg)" >> $O/log/run.log
 java -cp out cello.plan.EvalV06 $d $O/ev --agv 12 --buffer 3 --map $MAP --speed 40 > $O/ev/$n.tmp 2>>$O/log/err.log && mv $O/ev/$n.tmp $O/ev/$n.jsonl || { echo "FAIL eval $n" >> $O/log/run.log; continue; }
 java -cp out cello.plan.FinalEvalV05 $O/reg/$n $MAP $d >> $O/log/reg.log 2>>$O/log/err.log || echo "FAIL reg $n" >> $O/log/run.log
 java -cp out cello.plan.ExportInstance $d $O/in/$n.json --agv 12 --buffer 3 --map $MAP --speed 40 >> $O/log/exp.log 2>>$O/log/err.log || echo "FAIL export $n" >> $O/log/run.log
 python3 opt/v06/judge_lb.py $O/in/$n.json >> $O/lb.jsonl 2>>$O/log/err.log || echo "FAIL lb $n" >> $O/log/run.log
 for e in $O/ev/$n.*.events.json $O/reg/$n/*__*.json; do python3 opt/exact/verify_schedule.py $O/in/$n.json $e > $O/log/v.tmp 2>&1; echo "{\"scenario\":\"$n\",\"file\":\"$(basename $e)\",\"rc\":$?,\"out\":$(python3 -c 'import json,sys;print(json.dumps(open(sys.argv[1]).read()[:1500]))' $O/log/v.tmp)}" >> $O/verify.jsonl; done
done
for f in $(ls $O/in/*_n10_*.json 2>/dev/null); do n=$(basename $f .json); grep -q "\"$n\"" $O/exact10.jsonl 2>/dev/null || python3 opt/v06/cp_exact.py $f 600 4 >> $O/exact10.jsonl 2>>$O/log/err.log; done
echo "$(date -u +%FT%TZ) DONE" >> $O/log/run.log
