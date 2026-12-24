cd /tmp/cp/o1; mkdir -p loss
until grep -q 'end s1' stage.log; do sleep 2; done
echo "$(date +%H:%M:%S) loss10" >> stage.log
ls inst | grep n10 | sed 's/.json//' | xargs -P2 -I{} bash -c '[ -s loss/{}.json ] || python3 /tmp/cp/repo/MES/backend/plan/opt/exact/loss_levels.py inst/{}.json ev/{}.MAKESPAN5.json kpi/{}.kpi 120 2 loss/{}.json >> loss.log 2>&1'
echo "$(date +%H:%M:%S) end loss10" >> stage.log
bash run.sh s2; for c in dev23_n60 dev25_n60 dev49_n60; do bash run.sh g $c; bash run.sh f $c; done; bash run.sh s4
