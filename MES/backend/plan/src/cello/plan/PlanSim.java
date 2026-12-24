package cello.plan;

import java.util.ArrayList;
import java.util.List;

/**
 * 백엔드 쪽 계산. docs/07_Unreal_시뮬레이션_상세설계.md §2~§5 를 보고 따로 만든 것이다.
 * Unreal 코어의 코드를 옮겨 쓰지 않았고, 두 결과가 같으면 규칙 해석이 같다는 뜻이다.
 */
final class PlanSim {
    enum State { PENDING, MOVING, QUEUED, SETUP, WORKING, BLOCKED, DONE }

    static final class Event {
        double t;
        String kind;
        String vehicleId = "", agvId = "", cellId = "", rule = "", from = "", to = "", fromModel = "", toModel = "";
        double durationSec;
        /** vehicle.completed의 납기(초)와 여유(초). 납기가 없으면 dueSec는 -1. */
        double dueSec = -1;
        double marginSec;
    }

    private static final class Vehicle {
        Scenario.VehicleOrder order;
        State state = State.PENDING;
        int process;
        int cell = -1;
        int target = -1;
        int agv = -1;
        double time;
        double blockedSince;
        boolean reportedWait;
    }

    private static final class Cell {
        Scenario.CellDef def;
        String lastModel = "";
        int current = -1;
        /** 이 셀에 배정한 작업시간 누적(BALANCE 점수용). */
        double assignedWork;
        /** v0.4 BALANCE balanceBy용: 배정 대수, 배정 시점의 예상 셋업 누적. */
        int assignedCount;
        double assignedSetup;
        final List<Integer> reserved = new ArrayList<>();
    }

    private static final class Agv {
        double freeSince;
        boolean returning;
        boolean free = true;
    }

    private final Scenario sc;
    private final List<Vehicle> vehicles = new ArrayList<>();
    private final List<Cell> cells = new ArrayList<>();
    private final List<Agv> agvs = new ArrayList<>();
    final List<Event> events = new ArrayList<>();
    private double now;
    /** null이면 기존 동작(확정된 투입 순서·시각을 따른다). */
    private final Strategy strategy;

    PlanSim(Scenario sc) {
        this(sc, null);
    }

    PlanSim(Scenario sc, StrategySpec spec) {
        this.sc = sc;
        this.strategy = spec == null ? null : Strategies.create(spec);
        for (Scenario.VehicleOrder o : sc.vehicles) {
            Vehicle v = new Vehicle();
            v.order = o;
            vehicles.add(v);
        }
        for (Scenario.CellDef d : sc.cells) {
            Cell c = new Cell();
            c.def = d;
            cells.add(c);
        }
        for (int k = 0; k < sc.agvCount; k++) agvs.add(new Agv());
        if (strategy != null) findBottleneck();
        if (strategy != null && strategy.wantsPlan()) strategy.setPlan(buildPlan());
    }

    /** v0.5: 병목 계획 입력(차량별 head·작업·tail·납기, 병목 셀 셋업 표)을 만들어 BottleneckPlan을 부른다. opt/bounds.py head_tail과 같은 식. */
    /** v0.6 실험 도구용(읽기 전용): MAKESPAN 전략이 만든 병목 계획(없으면 null). */
    BottleneckPlan madePlan() {
        return strategy instanceof Strategies.Makespan ? ((Strategies.Makespan) strategy).plan() : null;
    }

    /** v0.6 실험 도구용: 병목 계획 입력(차량별 head·작업·tail). */
    List<BottleneckPlan.Job> planJobs() {
        return lastJobs;
    }

    private List<BottleneckPlan.Job> lastJobs = new ArrayList<>();
    double[][] lastSetup;
    int[] lastCells;

    private int variantOrder, variantPick;

    /** v0.6 실험 도구용: 같은 입력으로 변형 계획(덩어리 안 순서·나눔 순위)을 만든다. */
    BottleneckPlan buildPlanVariant(int blockOrder, int pick) {
        variantOrder = blockOrder;
        variantPick = pick;
        try {
            return buildPlan();
        } finally {
            variantOrder = 0;
            variantPick = 0;
        }
    }

    private int candK;
    private boolean candInside;
    private List<BottleneckPlan> lastCands = new ArrayList<>();

    /** v0.7 후보용: 같은 입력으로 병목 계획을 한 번 계산해 후보 계획 목록을 만든다(BottleneckPlan.makeAll). 첫 원소 = v0.5 기본 계획. */
    List<BottleneckPlan> buildPlanCandidates(int k, boolean inside) {
        candK = k;
        candInside = inside;
        try {
            buildPlan();
            return lastCands;
        } finally {
            candK = 0;
        }
    }

    private final java.util.Map<String, Integer> stageIdx = new java.util.HashMap<>();

    private int stageIndex(String type) {
        return stageIdx.computeIfAbsent(type, x -> stageIdx.size());
    }

    private BottleneckPlan buildPlan() {
        List<Integer> bcells = new ArrayList<>();
        for (int c = 0; c < cells.size(); c++) if (cells.get(c).def.type.equals(bottleneck)) bcells.add(c);
        if (bcells.size() != 2) return null;
        java.util.Map<String, Integer> mi = new java.util.LinkedHashMap<>();
        for (Vehicle v : vehicles) mi.putIfAbsent(v.order.model, mi.size());
        List<String> ms = new ArrayList<>(mi.keySet());
        double[][] S = new double[ms.size()][ms.size()];
        for (int a = 0; a < ms.size(); a++) for (int b = 0; b < ms.size(); b++) {
            S[a][b] = setupTime(cells.get(bcells.get(0)), ms.get(a), ms.get(b));
            if (S[a][b] != setupTime(cells.get(bcells.get(1)), ms.get(a), ms.get(b))) return null;
        }
        List<BottleneckPlan.Job> jobs = new ArrayList<>();
        for (int k = 0; k < vehicles.size(); k++) {
            Vehicle v = vehicles.get(k);
            List<String> flow = sc.processFlow.get(v.order.model);
            int bi = flow.indexOf(bottleneck);
            if (bi < 0) continue;
            double head = 0, tail = 0;
            for (int s = 0; s < flow.size(); s++) {
                double inm = minMoveInto(flow.get(s), s == 0 ? null : flow.get(s - 1));
                double w = workTime(v, flow.get(s));
                if (s <= bi) head += inm;
                if (s < bi) head += w;
                if (s > bi) tail += w + inm;
            }
            java.util.List<double[]> down = new ArrayList<>();
            for (int s = bi + 1; s < flow.size(); s++) {
                int cap = 0;
                for (Cell c : cells) if (c.def.type.equals(flow.get(s))) cap++;
                down.add(new double[] {stageIndex(flow.get(s)), minMoveInto(flow.get(s), flow.get(s - 1)), workTime(v, flow.get(s)), cap});
            }
            BottleneckPlan.Job j = new BottleneckPlan.Job();
            j.vehicle = k;
            j.model = mi.get(v.order.model);
            j.head = head;
            j.work = workTime(v, bottleneck);
            j.tail = tail;
            j.down = down;
            j.due = v.order.dueSec >= 0 ? v.order.dueSec : 1e12;
            jobs.add(j);
        }
        int[] bc = {bcells.get(0), bcells.get(1)};
        lastJobs = jobs;
        lastSetup = S;
        lastCells = bc;
        if (candK > 0) {
            lastCands = BottleneckPlan.makeAll(jobs, S, bc, vehicles.size(), strategy.param("planMarginSec", 3600), 0.03, 300, variantOrder, candK, candInside);
            return lastCands.isEmpty() ? null : lastCands.get(0);
        }
        return BottleneckPlan.make(jobs, S, bc, vehicles.size(), strategy.param("planMarginSec", 3600), 0.03, 300, variantOrder, variantPick, (int) strategy.param("bnRefine", 0));
    }

    /** 종류 to의 셀로 들어가는 최소 이동시간(prevType이 null이면 입고에서). 갈 수 없는 길은 뺀다. */
    private double minMoveInto(String to, String prevType) {
        double best = Double.MAX_VALUE;
        for (int c = 0; c < cells.size(); c++) {
            if (!cells.get(c).def.type.equals(to)) continue;
            for (int p = -1; p < cells.size(); p++) {
                if (prevType == null ? p != -1 : (p < 0 || !cells.get(p).def.type.equals(prevType))) continue;
                try {
                    best = Math.min(best, moveTime(p, c));
                } catch (IllegalStateException e) {
                    // 갈 수 없는 길
                }
            }
        }
        return best == Double.MAX_VALUE ? 0 : best;
    }

    boolean runToEnd(double maxTime) {
        while (!finished() && now <= maxTime) step();
        while (agvs.stream().anyMatch(a -> a.returning) && now <= maxTime) step();
        return finished();
    }

    private boolean finished() {
        return vehicles.stream().allMatch(v -> v.state == State.DONE);
    }

    private void step() {
        returnAgvs();
        finishWork();
        moveBlocked();
        arrive();
        startWork();
        release();
        now += sc.stepSec;
    }

    // 1. 작업 완료(다음 셀 선택), 셋업 완료, 빈 AGV 복귀
    private void returnAgvs() {
        for (int k = 0; k < agvs.size(); k++) {
            Agv a = agvs.get(k);
            if (a.returning && a.freeSince <= now) {
                a.returning = false;
                a.free = true;
                add("agv.returnEnd", null, -1, k);
            }
        }
    }

    private void finishWork() {
        for (int k = 0; k < vehicles.size(); k++) {
            Vehicle v = vehicles.get(k);
            if (v.state == State.SETUP && v.time <= now) beginWork(k);
            if (v.state != State.WORKING || v.time > now) continue;

            add("vehicle.cellOut", v, v.cell, v.agv);
            v.process++;
            if (v.process >= sc.processFlow.get(v.order.model).size()) {
                Event done = add("vehicle.completed", v, -1, v.agv);
                if (v.order.dueSec >= 0) {
                    done.dueSec = v.order.dueSec;
                    done.marginSec = v.order.dueSec - done.t;
                }
                leaveCell(k);
                v.state = State.DONE;
                Agv a = agvs.get(v.agv);
                a.returning = true;
                a.freeSince = now + moveTime(v.cell, -1);
                Event e = add("agv.returnStart", null, -1, v.agv);
                e.from = cellName(v.cell);
                e.to = "IN";
            } else {
                String[] rule = new String[1];
                v.target = selectCell(v, rule);
                v.state = State.BLOCKED;
                v.blockedSince = now;
                add("vehicle.cellSelected", v, v.target, v.agv).rule = rule[0];
                if (!hasRoom(v.target)) add("vehicle.blockStart", v, v.cell, v.agv);
            }
        }
    }

    // 2. 블로킹 차량 출발 (먼저 막힌 순, 같으면 투입 순서)
    private void moveBlocked() {
        while (true) {
            int best = -1;
            for (int k = 0; k < vehicles.size(); k++) {
                Vehicle v = vehicles.get(k);
                if (v.state == State.BLOCKED && hasRoom(v.target) && (best < 0 || v.blockedSince < vehicles.get(best).blockedSince)) best = k;
            }
            if (best < 0) return;
            Vehicle v = vehicles.get(best);
            if (v.blockedSince < now) add("vehicle.blockEnd", v, v.cell, v.agv);
            leaveCell(best);
            beginMove(best, v.target);
        }
    }

    // 3. 도착
    private void arrive() {
        for (Vehicle v : vehicles) {
            if (v.state == State.MOVING && v.time <= now) {
                v.state = State.QUEUED;
                v.cell = v.target;
                v.time = now;
                add("agv.arrive", v, v.cell, v.agv);
                // 셀이 차 있거나, 먼저 도착해 기다리는 차가 있으면 이 차도 대기열에 선다.
                if (cells.get(v.cell).current >= 0 || hasQueued(v)) add("vehicle.queueIn", v, v.cell, v.agv);
            }
        }
    }

    /** 같은 셀 앞에서 이미 기다리는 다른 차가 있는가. */
    private boolean hasQueued(Vehicle self) {
        for (Vehicle o : vehicles) {
            if (o != self && o.state == State.QUEUED && o.cell == self.cell) return true;
        }
        return false;
    }

    // 4. 셀 작업 시작 (먼저 도착한 순, 같으면 투입 순서)
    private void startWork() {
        // 셀별 대기 차량 목록(차량 번호 순)을 한 번만 만든다. 한 셀이 차를 받아도 다른 셀의 대기 목록은 바뀌지 않는다(차는 자기 셀 앞에서만 기다림).
        List<List<Integer>> byCell = null;
        for (int c = 0; c < cells.size(); c++) {
            Cell cell = cells.get(c);
            if (cell.current >= 0) continue;
            int next = -1;
            if (strategy != null) {
                if (byCell == null) {
                    byCell = new ArrayList<>();
                    for (int q = 0; q < cells.size(); q++) byCell.add(new ArrayList<>());
                    for (int k = 0; k < vehicles.size(); k++) {
                        Vehicle v = vehicles.get(k);
                        if (v.state == State.QUEUED && v.cell >= 0) byCell.get(v.cell).add(k);
                    }
                }
                next = pickQueuedByStrategy(c, byCell.get(c));
            } else {
                for (int k = 0; k < vehicles.size(); k++) {
                    Vehicle v = vehicles.get(k);
                    if (v.state == State.QUEUED && v.cell == c && (next < 0 || v.time < vehicles.get(next).time)) next = k;
                }
            }
            if (next < 0) continue;
            Vehicle v = vehicles.get(next);
            cell.current = next;
            String previous = cell.lastModel;
            double setup = setupTime(cell, previous, v.order.model);
            cell.lastModel = v.order.model;
            if (setup > 0) {
                v.state = State.SETUP;
                v.time = now + setup;
                Event e = add("vehicle.setup", v, c, v.agv);
                e.fromModel = previous;
                e.toModel = v.order.model;
                e.durationSec = setup;
            } else {
                beginWork(next);
            }
        }
    }

    // 5. 투입 (투입 순서대로, 앞 차가 못 나가면 뒤 차도 기다린다)
    private void release() {
        if (strategy != null) {
            releaseByStrategy();
            return;
        }
        for (int k = 0; k < vehicles.size(); k++) {
            Vehicle v = vehicles.get(k);
            if (v.state != State.PENDING) continue;
            if (v.order.releaseAt > now) return;

            int agv = freeAgv();
            if (agv < 0) {
                if (!v.reportedWait) {
                    v.reportedWait = true;
                    add("vehicle.releaseWait", v, -1, -1);
                }
                return;
            }
            String[] rule = new String[1];
            int cell = selectCell(v, rule);
            if (!hasRoom(cell)) return;

            agvs.get(agv).free = false;
            v.agv = agv;
            add("vehicle.released", v, -1, agv);
            add("vehicle.cellSelected", v, cell, agv).rule = rule[0];
            v.target = cell;
            beginMove(k, cell);
        }
    }

    /** 규칙 순서대로 비교한다. 값이 다른 첫 규칙이 그 비교를 결정하고, 그 규칙 이름을 남긴다. */
    private int selectCell(Vehicle v, String[] outRule) {
        if (strategy != null) return selectCellByStrategy(v, outRule);
        String type = sc.processFlow.get(v.order.model).get(v.process);
        outRule[0] = "";
        int best = -1;
        for (int k = 0; k < cells.size(); k++) {
            if (!cells.get(k).def.type.equals(type)) continue;
            if (best < 0) {
                best = k;
                continue;
            }
            for (String rule : sc.cellRules) {
                double mine = score(rule, v, cells.get(k), k);
                double theirs = score(rule, v, cells.get(best), best);
                if (Math.abs(mine - theirs) > 1e-4) {
                    outRule[0] = rule;
                    if (mine < theirs) best = k;
                    break;
                }
            }
        }
        if (best < 0) throw new IllegalStateException("공정 " + type + "를 처리할 셀이 없습니다");
        return best;
    }

    private double score(String rule, Vehicle v, Cell cell, int cellIndex) {
        switch (rule) {
            case "noSetup":
                return cell.lastModel.equals(v.order.model) ? 0 : 1;
            case "shortestWait":
                return expectedWait(cell, v.order.model);
            case "dedicated":
                return dedicatedPenalty(cell, cellIndex, v.order.model);
            case "nearest":
                if (sc.routes == null) return 0;
                double d = sc.routes.distance(pointOf(v.cell), pointOf(cellIndex));
                return d < 0 ? 0 : d;
            default:
                throw new IllegalArgumentException("알 수 없는 셀 규칙: " + rule);
        }
    }

    /**
     * 파워트레인 전담. 파워트레인에 따라 셋업이 갈리는 셀 종류(예: 샤시 메리지)에서만 적용한다.
     * 같은 종류 셀을 순서대로 세어 짝수 번째(0, 2, ...)는 HEV 전담, 홀수 번째는 EV 전담으로 본다.
     * 전담 셀이면 0, 아니면 1. 적용 대상이 아니면 0이라 구별하지 않는다.
     */
    private double dedicatedPenalty(Cell cell, int cellIndex, String model) {
        Scenario.SetupRule rule = sc.setupRules.get(cell.def.type);
        Scenario.ModelDef def = sc.models.get(model);
        if (rule == null || def == null || rule.modelChange >= 0 || rule.otherPowertrain <= rule.samePowertrain) return 0;
        int ordinal = 0;
        for (int k = 0; k < cellIndex; k++) if (cells.get(k).def.type.equals(cell.def.type)) ordinal++;
        boolean hevCell = ordinal % 2 == 0;
        return hevCell == def.powertrain.equals("HEV") ? 0 : 1;
    }

    /** 지금 작업의 남은 시간 + 이미 예약한 차들의 (셋업 + 작업) + 내 셋업. */
    private double expectedWait(Cell cell, String model) {
        double[] r = waitAndSetup(cell, model);
        return r[0] + r[1];
    }

    /** {셀이 비기까지 예상 대기(내 셋업 제외), 내 셋업}. */
    private double[] waitAndSetup(Cell cell, String model) {
        double wait = 0;
        String previous = cell.lastModel;
        if (cell.current >= 0) {
            Vehicle cur = vehicles.get(cell.current);
            if (cur.state == State.SETUP) wait += cur.time - now + workTime(cur, cell.def.type);
            else if (cur.state == State.WORKING) wait += cur.time - now;
        }
        for (int idx : cell.reserved) {
            Vehicle o = vehicles.get(idx);
            if (idx != cell.current && (o.state == State.MOVING || o.state == State.QUEUED)) {
                wait += setupTime(cell, previous, o.order.model) + workTime(o, cell.def.type);
                previous = o.order.model;
            }
        }
        return new double[] {wait, setupTime(cell, previous, model)};
    }

    // ---- 전략 기반 의사결정 (strategy != null일 때만 쓴다) ----

    private String bottleneck = "";

    /** 공정 종류별 (총 표준 작업시간 ÷ 셀 수)가 가장 큰 종류. 셋업과 이동은 넣지 않은 단순 추정이다. */
    private void findBottleneck() {
        java.util.Map<String, Double> load = new java.util.HashMap<>();
        java.util.Map<String, Integer> count = new java.util.HashMap<>();
        for (Cell c : cells) count.merge(c.def.type, 1, Integer::sum);
        for (Vehicle v : vehicles) {
            for (String t : sc.processFlow.get(v.order.model)) load.merge(t, workTime(v, t), Double::sum);
        }
        double best = -1;
        for (java.util.Map.Entry<String, Double> e : load.entrySet()) {
            double u = e.getValue() / Math.max(1, count.getOrDefault(e.getKey(), 1));
            if (u > best) { best = u; bottleneck = e.getKey(); }
        }
    }

    private final View view = new View() {
        @Override public double now() { return now; }
        @Override public String bottleneckType() { return bottleneck; }
        @Override public int inFlowAt(String type) {
            int n = 0;
            for (Cell c : cells) if (c.def.type.equals(type)) n += c.reserved.size();
            return n;
        }
        @Override public int capacityAt(String type) {
            int n = 0;
            for (Cell c : cells) if (c.def.type.equals(type)) n += 1 + sc.bufferSize.getOrDefault(type, 0);
            return n;
        }
        @Override public double slackNow(int k) { return slackOf(k); }
        @Override public int bottleneckCells() {
            int n = 0;
            for (Cell c : cells) if (c.def.type.equals(bottleneck)) n++;
            return n;
        }
        @Override public String modelOf(int k) { return vehicles.get(k).order.model; }
        @Override public double bottleneckSetup(String from, String to) {
            if (from.isEmpty()) return 0;
            for (Cell c : cells) if (c.def.type.equals(bottleneck)) return setupTime(c, from, to);
            return 0;
        }
    };

    /** 납기 − (지금 + 현재 공정부터 남은 표준 작업시간 합). 납기가 없으면 NO_DUE. */
    private double slackOf(int k) {
        Vehicle v = vehicles.get(k);
        if (v.order.dueSec < 0) return Candidate.NO_DUE;
        List<String> flow = sc.processFlow.get(v.order.model);
        double rest = 0;
        for (int p = v.process; p < flow.size(); p++) rest += workTime(v, flow.get(p));
        return v.order.dueSec - (now + rest);
    }

    /**
     * v0.4 납기 보호(dueGuard). 병목 공정이 (이미 투입한 차량의 남은 병목 작업) → (투입 대기 차량을 납기 순으로) 처리한다고 보고
     * 투입 대기 차량마다 예상 완료를 구한다.
     *   병목 시작 = now + max(병목 앞 표준 작업 합, (진행 중 병목 잔여 작업 + 납기 순으로 앞선 대기 차량의 병목 작업) ÷ 병목 셀 수)
     *   예상 완료 = 병목 시작 + 내 병목 작업 + 병목 뒤 표준 작업 합
     * 예상 완료 + margin > 납기인 차량을 돌려준다. 셋업·이동·병목 외 대기는 넣지 않은 추정이며 margin이 그 몫이다.
     */
    private java.util.Set<Integer> dueRisk(List<Integer> pending, double margin) {
        java.util.Set<Integer> out = new java.util.LinkedHashSet<>();
        int m = 0;
        for (Cell c : cells) if (c.def.type.equals(bottleneck)) m++;
        if (m == 0) return out;
        double backlog = 0;
        for (Vehicle v : vehicles) {
            if (v.state == State.PENDING || v.state == State.DONE) continue;
            int idx = sc.processFlow.get(v.order.model).indexOf(bottleneck);
            if (idx < 0 || v.process > idx) continue;
            double work = workTime(v, bottleneck);
            if (v.process == idx && v.state == State.WORKING) backlog += Math.max(0, v.time - now);
            else if (v.process == idx && v.state == State.SETUP) backlog += Math.max(0, v.time - now) + work;
            else backlog += work;
        }
        backlog /= m;
        List<Integer> byDue = new ArrayList<>();
        for (int k : pending) if (vehicles.get(k).order.dueSec >= 0) byDue.add(k);
        byDue.sort((a, b) -> {
            int c = Double.compare(vehicles.get(a).order.dueSec, vehicles.get(b).order.dueSec);
            return c != 0 ? c : Integer.compare(a, b);
        });
        double ahead = 0;
        for (int k : byDue) {
            Vehicle v = vehicles.get(k);
            List<String> flow = sc.processFlow.get(v.order.model);
            int idx = flow.indexOf(bottleneck);
            double head = 0, tail = 0, pb = 0;
            for (int p = 0; p < flow.size(); p++) {
                double w = workTime(v, flow.get(p));
                if (idx < 0 || p < idx) head += w; else if (p == idx) pb = w; else tail += w;
            }
            double est = now + Math.max(head, backlog + ahead) + pb + tail;
            if (est + margin > v.order.dueSec) out.add(k);
            ahead += pb / m;
        }
        return out;
    }

    private int activeCount() {
        int n = 0;
        for (Vehicle v : vehicles) if (v.state != State.PENDING && v.state != State.DONE) n++;
        return n;
    }

    /**
     * 투입 결정. 확정된 순서·시각을 쓰지 않고 지금 상태에서 정한다.
     * 1) 투입 시점 게이트 → 2) 후보 차량 범위 → 3) 차량마다 최선 셀 → 4) 차량 비교 순으로 1대를 고른다.
     * AGV가 비고 그 셀에 자리가 있을 때만 투입한다.
     */
    private void releaseByStrategy() {
        while (true) {
            List<Integer> pending = new ArrayList<>();
            for (int k = 0; k < vehicles.size(); k++) if (vehicles.get(k).state == State.PENDING) pending.add(k);
            if (pending.isEmpty()) return;
            int maxWip = (int) strategy.param("maxWip", 0);
            if (maxWip > 0 && activeCount() >= maxWip) return;
            if (!strategy.mayRelease(view)) return;

            if (freeAgv() < 0) {
                Vehicle head = vehicles.get(pending.get(0));
                if (!head.reportedWait) {
                    head.reportedWait = true;
                    add("vehicle.releaseWait", head, -1, -1);
                }
                return;
            }
            List<Integer> pool = new ArrayList<>(strategy.strictOrder() ? pending.subList(0, 1) : strategy.releasePool(pending, view));
            // v0.4 납기 보호: 납기 위험 차량은 전략의 후보 범위와 상관없이 후보에 넣고 먼저 비교한다.
            java.util.Set<Integer> risk = !strategy.strictOrder() && strategy.dueGuard()
                ? dueRisk(pending, strategy.guardMarginSec()) : java.util.Collections.emptySet();
            for (int k : risk) if (!pool.contains(k)) pool.add(k);
            // 필수 주문 차량은 전략의 후보 범위(캠페인·창)와 상관없이 항상 후보에 넣는다.
            for (int k : pending) {
                String oid = vehicles.get(k).order.orderId;
                if (!oid.isEmpty() && strategy.spec.requiredOrderIds.contains(oid) && !pool.contains(k)) pool.add(k);
            }
            Candidate best = null;
            for (int k : pool) {
                String type = sc.processFlow.get(vehicles.get(k).order.model).get(0);
                Candidate bc = null;
                for (int c = 0; c < cells.size(); c++) {
                    if (!cells.get(c).def.type.equals(type) || !hasRoom(c)) continue;
                    Candidate x = candidate(k, c);
                    x.atRisk = risk.contains(k);
                    if (bc == null || strategy.compareCells(x, bc) < 0) bc = x;
                }
                if (bc != null && (best == null || strategy.compareVehicles(bc, best) < 0)) best = bc;
            }
            if (best == null) return;

            int agv = freeAgv();
            Vehicle v = vehicles.get(best.vehicle);
            agvs.get(agv).free = false;
            v.agv = agv;
            assign(best);
            add("vehicle.released", v, -1, agv);
            add("vehicle.cellSelected", v, best.cell, agv).rule = strategy.id();
            v.target = best.cell;
            strategy.onRelease(v.order.model);
            beginMove(best.vehicle, best.cell);
        }
    }

    /** 다음 공정 셀 선택: 같은 차량의 후보 셀 중 전략이 가장 좋다고 보는 셀. */
    private int selectCellByStrategy(Vehicle v, String[] outRule) {
        String type = sc.processFlow.get(v.order.model).get(v.process);
        int vi = vehicles.indexOf(v);
        Candidate best = null;
        for (int c = 0; c < cells.size(); c++) {
            if (!cells.get(c).def.type.equals(type)) continue;
            Candidate x = candidate(vi, c);
            if (best == null || strategy.compareCells(x, best) < 0) best = x;
        }
        if (best == null) throw new IllegalStateException("공정 " + type + "를 처리할 셀이 없습니다");
        assign(best);
        outRule[0] = strategy.id();
        return best.cell;
    }

    private void assign(Candidate x) {
        Cell c = cells.get(x.cell);
        c.assignedWork += x.work;
        c.assignedCount++;
        c.assignedSetup += x.setup;
    }

    /** 셀 수락: 셀 c가 비었을 때 대기열에서 시작할 차량. 대기열이 비면 -1. */
    private int pickQueuedByStrategy(int c, List<Integer> waiting) {
        if (waiting.isEmpty()) return -1;
        List<Queued> queue = new ArrayList<>();
        for (int k : waiting) {
            Vehicle v = vehicles.get(k);
            Queued q = new Queued();
            q.vehicle = k;
            q.arrivedAt = v.time;
            q.seq = k;
            q.model = v.order.model;
            q.work = workTime(v, cells.get(c).def.type);
            q.slack = slackOf(k);
            q.required = !v.order.orderId.isEmpty() && strategy.spec.requiredOrderIds.contains(v.order.orderId);
            queue.add(q);
        }
        if (queue.isEmpty()) return -1;
        // 필수 주문 차량이 기다리고 있으면 그 중에서 납기 여유가 가장 작은 차를 먼저 받는다.
        int req = -1;
        for (int i = 0; i < queue.size(); i++) {
            if (!queue.get(i).required) continue;
            if (req < 0 || Strategy.cmp(queue.get(i).slack, queue.get(req).slack) < 0) req = i;
        }
        if (req >= 0) return queue.get(req).vehicle;
        int i = strategy.pickQueued(cells.get(c).lastModel, queue);
        return queue.get(i).vehicle;
    }

    /** 지금 상태에서 차량 k를 셀 c에 보낸다고 가정한 예상값. docs/09 §3 산출식. */
    private Candidate candidate(int k, int c) {
        Vehicle v = vehicles.get(k);
        Cell cell = cells.get(c);
        String model = v.order.model;
        List<String> flow = sc.processFlow.get(model);
        Candidate x = new Candidate();
        x.vehicle = k;
        x.cell = c;
        x.seq = k;
        x.model = model;
        x.required = !v.order.orderId.isEmpty() && strategy.spec.requiredOrderIds.contains(v.order.orderId);
        if (v.order.dueSec >= 0) x.dueSec = v.order.dueSec;
        double[] ws = waitAndSetup(cell, model);
        x.waitBefore = ws[0];
        x.setup = ws[1];
        x.work = workTime(v, cell.def.type);
        x.arrival = now + moveTime(v.cell, c);
        x.start = Math.max(x.arrival, now + x.waitBefore);
        x.f = x.start + x.setup + x.work;
        for (int p = v.process + 1; p < flow.size(); p++) x.remaining += workTime(v, flow.get(p));
        x.totalWork = x.work + x.remaining;
        if (v.order.dueSec >= 0) {
            x.vehicleSlack = v.order.dueSec - (now + x.totalWork);
            x.pairSlack = v.order.dueSec - (x.f + x.remaining);
            x.criticalRatio = (v.order.dueSec - now) / Math.max(1.0, x.totalWork);
        } else {
            x.vehicleSlack = Candidate.NO_DUE;
            x.pairSlack = Candidate.NO_DUE;
            x.criticalRatio = Candidate.NO_DUE;
        }
        if (v.process + 1 < flow.size()) {
            String next = flow.get(v.process + 1);
            double bestWait = Double.MAX_VALUE;
            for (int c2 = 0; c2 < cells.size(); c2++) {
                if (!cells.get(c2).def.type.equals(next)) continue;
                double free = now + waitAndSetup(cells.get(c2), model)[0];
                bestWait = Math.min(bestWait, Math.max(0, free - (x.f + moveTime(c, c2))));
            }
            x.w = bestWait == Double.MAX_VALUE ? 0 : bestWait;
        }
        if (sc.routes != null) {
            double d = sc.routes.distance(pointOf(v.cell), pointOf(c));
            x.distance = d < 0 ? 0 : d;
        }
        int bi = flow.indexOf(bottleneck);
        for (int p = v.process; p < flow.size(); p++) {
            double w = workTime(v, flow.get(p));
            if (bi < v.process || p > bi) x.bnTail += w;
            else if (p < bi) x.bnHead += w;
            else x.bnWork = w;
        }
        x.cellAssigned = cell.assignedWork;
        x.cellAssignedCount = cell.assignedCount;
        x.cellAssignedSetup = cell.assignedSetup;
        double sum = 0;
        int n = 0;
        for (Cell o : cells) if (o.def.type.equals(cell.def.type)) { sum += o.assignedWork; n++; }
        x.typeMeanAssigned = n == 0 ? 0 : sum / n;
        return x;
    }

    // ---- v0.5 최적화 실험용 읽기 전용 접근자(동작 변경 없음) ----
    double workOf(int vehicle, String type) { return workTime(vehicles.get(vehicle), type); }
    double setupOf(int cell, String from, String to) { return setupTime(cells.get(cell), from, to); }
    /** from·to는 셀 번호, -1이면 입고(IN). */
    double moveOf(int from, int to) { return moveTime(from, to); }

    private double setupTime(Cell cell, String from, String to) {
        if (from.isEmpty() || from.equals(to)) return 0;
        if (sc.setupRules.isEmpty()) return sc.setupTime.getOrDefault(cell.def.type, 0.0);
        Scenario.SetupRule rule = sc.setupRules.get(cell.def.type);
        if (rule == null) return 0;
        if (rule.modelChange >= 0) return rule.modelChange;
        Scenario.ModelDef a = sc.models.get(from);
        Scenario.ModelDef b = sc.models.get(to);
        boolean same = a != null && b != null && a.powertrain.equals(b.powertrain);
        return Math.max(0, same ? rule.samePowertrain : rule.otherPowertrain);
    }

    /** 차종의 공정별 작업 시간에 옵션의 추가 시간을 더한다. */
    private double workTime(Vehicle v, String type) {
        Double std = v.order.stdSec.get(type);
        if (std != null) return std;
        if (sc.models.isEmpty()) return sc.workTime.getOrDefault(type, 0.0);
        double seconds = sc.models.get(v.order.model).workSec.getOrDefault(type, 0.0);
        for (String option : v.order.options) {
            seconds += sc.optionAddSec.getOrDefault(option, java.util.Collections.emptyMap()).getOrDefault(type, 0.0);
        }
        return seconds;
    }

    private boolean hasRoom(int cell) {
        Cell c = cells.get(cell);
        return c.reserved.size() < 1 + sc.bufferSize.getOrDefault(c.def.type, 0);
    }

    private int freeAgv() {
        int best = -1;
        for (int k = 0; k < agvs.size(); k++) {
            if (agvs.get(k).free && (best < 0 || agvs.get(k).freeSince < agvs.get(best).freeSince)) best = k;
        }
        return best;
    }

    private void beginMove(int vehicle, int cell) {
        Vehicle v = vehicles.get(vehicle);
        cells.get(cell).reserved.add(vehicle);
        v.state = State.MOVING;
        v.target = cell;
        v.time = now + moveTime(v.cell, cell);
        Event e = add("agv.depart", v, cell, v.agv);
        e.from = cellName(v.cell);
        e.to = cellName(cell);
    }

    private void beginWork(int vehicle) {
        Vehicle v = vehicles.get(vehicle);
        v.state = State.WORKING;
        double duration = workTime(v, cells.get(v.cell).def.type);
        v.time = now + duration;
        // 화면이 팔 동작 길이를 정할 수 있게 작업 시간(초)을 싣는다(Unreal 코어와 같다).
        add("vehicle.cellIn", v, v.cell, v.agv).durationSec = duration;
    }

    private void leaveCell(int vehicle) {
        Vehicle v = vehicles.get(vehicle);
        cells.get(v.cell).reserved.remove(Integer.valueOf(vehicle));
        cells.get(v.cell).current = -1;
    }

    /** 셀 from(-1이면 입고)에서 셀 to(-1이면 입고)까지. 길 표가 없으면 고정 시간, 있으면 거리 ÷ 속도를 스텝 단위로 올림. */
    private double moveTime(int from, int to) {
        if (sc.routes == null) return sc.travelTimeSec;
        double distance = sc.routes.distance(pointOf(from), pointOf(to));
        if (distance < 0) throw new IllegalStateException("갈 수 없는 길: " + cellName(from) + " -> " + cellName(to));
        double seconds = distance / sc.agvSpeedCmPerSec;
        return Math.ceil(seconds / sc.stepSec - 1e-4) * sc.stepSec;
    }

    private String pointOf(int cell) {
        return cell < 0 ? sc.entryPoint : sc.cellPoint.get(cells.get(cell).def.id);
    }

    private String cellName(int cell) {
        return cell < 0 ? "IN" : cells.get(cell).def.id;
    }

    private Event add(String kind, Vehicle v, int cell, int agv) {
        Event e = new Event();
        e.t = now;
        e.kind = kind;
        if (v != null) e.vehicleId = v.order.id;
        if (cell >= 0) e.cellId = cells.get(cell).def.id;
        if (agv >= 0) e.agvId = String.format("AGV-%02d", agv + 1);
        events.add(e);
        return e;
    }
}
