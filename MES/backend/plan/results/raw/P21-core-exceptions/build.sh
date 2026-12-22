cd /tmp/w/coreexp/A; SRC=""; for f in BottleneckPlan Core Export Loader Routes Strategy Traffic; do SRC="$SRC Sim/CELLOSim$f.cpp"; done
g++ -std=c++20 -O2 -I../shim -I. -ISim -o ../drive ../drive.cpp $SRC 2>&1 | grep -E "error|undefined" | head
