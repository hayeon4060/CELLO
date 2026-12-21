#!/usr/bin/env bash
# 전략 비교 실험을 한 번에 돌려 표를 만든다. 사용: scripts/run-strategy-experiments.sh [결과 파일]
# 조건은 프로젝트 기준: AGV 12대, 셀 앞 버퍼 3칸, map_hong_factoryrun, AGV 40 cm/s.
set -euo pipefail
cd "$(dirname "$0")/.."
DATA=../../../UNREAL/TestData
OUT=${1:-/dev/stdout}
mkdir -p out && javac -encoding UTF-8 -d out src/cello/plan/*.java
COND="--agv 12 --buffer 3 --map $DATA/map_hong_factoryrun --speed 40"
run() { java -Dfile.encoding=UTF-8 -cp out cello.plan.Compare "$DATA/$1" $COND "${@:2}"; }
{
  echo "# 전략 비교 실험 결과 (자동 생성)"
  echo
  echo "조건: AGV 12대, 버퍼 3칸, map_hong_factoryrun, 40 cm/s, 작업시간 편차 0. 규칙 버전 0.1.0-draft."
  echo
  for sc in small v2_base8 v2_group5 v2_group10 v2_verify3 v2_mixed8 v2_due30 v2_due50 v2_due70 day100; do
    run "$sc"
  done
  echo "## 민감도 실험 (v2_due50, v2_group10, v2_verify3, day100)"
  echo
  for sc in v2_due50 v2_group10 v2_verify3 day100; do
    echo "### $sc"
    echo
    echo "| 설정 | 완료시간(h) | 최소 여유(분) | 지연 대수 | 총 지연(분) | 셋업(분/횟수) | 종류 내 격차(%p) |"
    echo "|---|---:|---:|---:|---:|---:|---:|"
    sens() { # 이름 전략 [--param ...]
      local label="$1"; shift
      run "$sc" --strategies "$1" "${@:2}" | grep -a '^| [A-Z]' | awk -F'|' -v L="$label" '{printf "| %s |%s|%s|%s|%s|%s|%s|\n", L, $4, $5, $8, $9, $10, $13}'
    }
    sens "MAKESPAN 기본" MAKESPAN
    sens "MAKESPAN setupWeight=1" MAKESPAN --param setupWeight=1
    sens "MAKESPAN setupWeight=3" MAKESPAN --param setupWeight=3
    sens "MAKESPAN loadWeight=1" MAKESPAN --param loadWeight=1
    sens "MAKESPAN loadWeight=3" MAKESPAN --param loadWeight=3
    sens "MAKESPAN setupWeight=1, loadWeight=1" MAKESPAN --param setupWeight=1 --param loadWeight=1
    sens "SETUP setupWeight=1" SETUP --param setupWeight=1
    sens "SETUP setupWeight=3" SETUP --param setupWeight=3
    sens "SETUP 기본(10)" SETUP
    sens "SETUP setupWeight=30" SETUP --param setupWeight=30
    sens "BALANCE beta=0.5" BALANCE --param beta=0.5
    sens "BALANCE 기본(1)" BALANCE
    sens "BALANCE beta=2" BALANCE --param beta=2
    sens "SLACK 납기위험 우선 끔" SLACK --param urgentFirst=0
    echo
  done
} > "$OUT"
