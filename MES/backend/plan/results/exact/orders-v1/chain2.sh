cd /tmp/cp/o1; until grep -q 'end f dev49' stage.log; do sleep 2; done
python3 /tmp/cp/repo/MES/backend/plan/opt/exact/prove_bound.py inst/dev25_n60.json kpi/dev25_n60.kpi 59167 4 s/dev25_n60.bound_proof.json > proof.log 2>&1
echo "$(date +%H:%M:%S) end proof" >> stage.log; bash run.sh s4
