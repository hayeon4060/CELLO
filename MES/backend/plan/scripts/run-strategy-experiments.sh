#!/usr/bin/env bash
# 전략 비교 실험을 처음부터 끝까지 다시 돌린다. 사용: scripts/run-strategy-experiments.sh [출력 폴더]
#  1) 기본값 전략 5종 비교(시나리오별 표)  2) 파라미터 격자 탐색 + 검증 + 미사용 시나리오 평가(Tune --unseen)
#  3) v0.4 격자 탐색(TuneV04 --search, 약 11분)  4) FIFO·v0.3·v0.4 비교 + 미사용 g1~g8(TuneV04 --eval --final)
# 조건은 프로젝트 기준: AGV 12대, 셀 앞 버퍼 3칸, map_hong_factoryrun, AGV 40 cm/s.
set -euo pipefail
cd "$(dirname "$0")/.."
DATA=../../../UNREAL/TestData
OUT=${1:-out-results}
mkdir -p out "$OUT" && javac -encoding UTF-8 -d out src/cello/plan/*.java
COND="--agv 12 --buffer 3 --map $DATA/map_hong_factoryrun --speed 40"
{
  echo "# 기본값 전략 비교 (자동 생성)"
  echo
  for sc in small v2_base8 v2_group5 v2_group10 v2_verify3 v2_mixed8 v2_due30 v2_due50 v2_due70 day100; do
    java -Dfile.encoding=UTF-8 -cp out cello.plan.Compare "$DATA/$sc" $COND
  done
} > "$OUT/defaults.md"
java -Dfile.encoding=UTF-8 -cp out cello.plan.Tune --unseen --out "$OUT/tune.md" --csv "$OUT/tune_grid.csv" > /dev/null
mkdir -p "$OUT/v0.4"
java -Dfile.encoding=UTF-8 -cp out cello.plan.TuneV04 --search --out "$OUT/v0.4/search.md" --csv "$OUT/v0.4/search_grid.csv" > /dev/null
java -Dfile.encoding=UTF-8 -cp out cello.plan.TuneV04 --eval --final --out "$OUT/v0.4/eval.md" > /dev/null
echo "완료: $OUT/defaults.md, $OUT/tune.md, $OUT/tune_grid.csv, $OUT/v0.4/search.md, $OUT/v0.4/search_grid.csv, $OUT/v0.4/eval.md"
