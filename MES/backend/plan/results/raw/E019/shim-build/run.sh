#!/usr/bin/env bash
# Java–Unreal 코어 정합 재현. Unreal 엔진 없이 g++(C++20)와 JDK 21만 쓴다. 저장소 파일은 바꾸지 않는다.
# 사용: bash run.sh <저장소 경로(193404d)> <빈 작업 폴더>
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd); R=$(cd "$1" && pwd); mkdir -p "$2"; W=$(cd "$2" && pwd)
P=$R/MES/backend/plan; C=$R/UNREAL/Source/CELLO
mkdir -p "$W/out" "$W/saved/Sim"
javac -encoding UTF-8 -d "$W/out" "$P"/src/cello/plan/*.java
cd "$P"
for V in strategy_cases strategy_cases_v0.4 strategy_cases_v0.5; do
  java -Dfile.encoding=UTF-8 -cp "$W/out" cello.plan.ExportPlans testvectors/$V.json "$R/UNREAL/TestData" "$W/saved/Sim" >"$W/export_$V.log"
done
cd "$C"
SRC=""; for f in BottleneckPlan Core Export Loader Routes Strategy Traffic; do SRC="$SRC Sim/CELLOSim$f.cpp"; done
g++ -std=c++20 -O2 -I"$S" -I. -ISim -ITests -o "$W/simtest" "$S/main.cpp" $SRC Tests/CELLOSimStrategyTest.cpp
PROJ=$R/UNREAL SAVED=$W/saved "$W/simtest" | tee "$W/simtest.log"
