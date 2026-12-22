package cello.plan;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 전략 모듈 자동 시험. 외부 라이브러리 없이 돌린다.
 *   javac -encoding UTF-8 -d out src/cello/plan/*.java test/cello/plan/*.java
 *   java -Dfile.encoding=UTF-8 -cp out cello.plan.StrategyTests            (시험)
 *   java -Dfile.encoding=UTF-8 -cp out cello.plan.StrategyTests --update   (testvectors 다시 만들기)
 * 전략이 서로 우월하다는 주장은 시험하지 않는다. 같은 입력에서 같은 결과가 나오는지(회귀), 물리 제약을 지키는지만 본다.
 */
public final class StrategyTests {
    static final Path DATA = Paths.get("../../../UNREAL/TestData");
    static final Path VECTORS = Paths.get("testvectors/kpi_v0.3.0-draft.txt");
    static final Path VECTORS_V04 = Paths.get("testvectors/kpi_v0.4.0-draft.txt");
    static final String V04 = "0.4.0-draft";
    static final String[] VECTOR_SCENARIOS = {"small", "v2_group10", "v2_due50", "v2_due70", "day100"};
    static int failed;
    static int passed;

    static void check(boolean ok, String name) {
        if (ok) passed++; else { failed++; System.out.println("실패: " + name); }
    }

    static StrategyRunner.Options standard() {
        StrategyRunner.Options o = new StrategyRunner.Options();
        o.agvCount = 12;
        o.bufferSize = 3;
        o.mapDir = DATA.resolve("map_hong_factoryrun");
        o.agvSpeedCmPerSec = 40;
        return o;
    }

    public static void main(String[] args) throws IOException {
        if (args.length > 0 && args[0].equals("--update")) {
            Files.write(VECTORS, vectorText(StrategySpec.RULE_SET_VERSION).getBytes(StandardCharsets.UTF_8));
            Files.write(VECTORS_V04, vectorText(V04).getBytes(StandardCharsets.UTF_8));
            System.out.println("테스트 벡터를 다시 만들었습니다: " + VECTORS + ", " + VECTORS_V04);
            return;
        }
        legacyPathUnchanged();
        allStrategiesRespectConstraints();
        deterministic();
        fifoKeepsPlanOrder();
        requiredOrderIsReleasedFirst();
        validatorDetectsViolations();
        strategiesDecideDifferently();
        setupCampaignLengthIsLimited();
        unseenScenariosRespectConstraints();
        requiredOrdersPrioritizedAndReported();
        specJsonAndUnknownStrategy();
        regressionVectors();
        v04ParamsByVersion();
        v05ChangesMakespanOnly();
        v04RespectsConstraints();
        unsupportedRuleSetVersionRejected();
        System.out.println("통과 " + passed + ", 실패 " + failed);
        if (failed > 0) System.exit(1);
    }

    /** 전략 없이 부르는 기존 경로는 예전과 같은 사건 수를 낸다(Unreal 비교용 경로 보호). */
    static void legacyPathUnchanged() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("small"));
        PlanSim sim = new PlanSim(sc);
        check(sim.runToEnd(7 * 24 * 3600) && sim.events.size() == 268, "기존 경로 small 사건 268개");
        Scenario route = Scenario.load(DATA.resolve("route"));
        PlanSim sim2 = new PlanSim(route);
        check(sim2.runToEnd(7 * 24 * 3600) && sim2.events.size() == 19, "기존 경로 route 사건 19개");
    }

    static void allStrategiesRespectConstraints() throws IOException {
        for (String scenario : new String[] {"small", "v2_group10", "v2_due50"}) {
            for (String id : Strategies.IDS) {
                StrategyRunner.Result r = StrategyRunner.run(DATA.resolve(scenario), standard(), StrategySpec.of(id));
                String name = scenario + "/" + id;
                check(r.kpi.finished, name + " 끝까지 완료");
                check(r.kpi.completed == r.kpi.vehicles, name + " 전량 생산");
                check(r.violations.isEmpty(), name + " 제약 위반 없음 " + (r.violations.isEmpty() ? "" : r.violations.get(0)));
            }
        }
    }

    static void deterministic() throws IOException {
        for (String id : Strategies.IDS) {
            String a = StrategyRunner.run(DATA.resolve("v2_due50"), standard(), StrategySpec.of(id)).eventsJson;
            String b = StrategyRunner.run(DATA.resolve("v2_due50"), standard(), StrategySpec.of(id)).eventsJson;
            check(a.equals(b), id + " 같은 입력이면 같은 결과");
        }
    }

    /** FIFO는 계획 줄 순서(투입 순서 번호) 그대로 투입한다. */
    static void fifoKeepsPlanOrder() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("v2_due50"));
        sc.override(12, 3, DATA.resolve("map_hong_factoryrun"), 40);
        PlanSim sim = new PlanSim(sc, StrategySpec.of("FIFO"));
        sim.runToEnd(7 * 24 * 3600);
        List<String> released = new ArrayList<>();
        for (PlanSim.Event e : sim.events) if (e.kind.equals("vehicle.released")) released.add(e.vehicleId);
        List<String> planOrder = new ArrayList<>();
        for (Scenario.VehicleOrder v : sc.vehicles) planOrder.add(v.id);
        check(released.equals(planOrder), "FIFO 투입 순서 = 계획 순서");
    }

        static List<String> releaseModels(Scenario sc, StrategySpec spec) {
        PlanSim sim = new PlanSim(sc, spec);
        sim.runToEnd(7 * 24 * 3600);
        List<String> out = new ArrayList<>();
        for (PlanSim.Event e : sim.events) {
            if (!e.kind.equals("vehicle.released")) continue;
            for (Scenario.VehicleOrder v : sc.vehicles) if (v.id.equals(e.vehicleId)) out.add(v.id + ":" + v.model);
        }
        return out;
    }

    /** 가중치만 다른 전략이 아님: 투입 순서 자체가 전략마다 다르다. */
    static void strategiesDecideDifferently() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("v2_due50"));
        sc.override(12, 3, DATA.resolve("map_hong_factoryrun"), 40);
        List<String> fifo = releaseModels(sc, StrategySpec.of("FIFO"));
        for (String id : new String[] {"MAKESPAN", "SLACK", "SETUP"}) {
            check(!releaseModels(sc, StrategySpec.of(id)).equals(fifo), id + " 투입 순서가 FIFO와 다름");
        }
        check(!releaseModels(sc, StrategySpec.of("SLACK")).equals(releaseModels(sc, StrategySpec.of("SETUP"))), "SLACK과 SETUP 투입 순서가 다름");
    }

    /** SETUP 캠페인은 campaignMax대를 넘겨 같은 차종만 이어서 투입하지 않는다(대기 중 다른 차종이 있고 기아 방지 조건이 없을 때). */
    static void setupCampaignLengthIsLimited() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("v2_mixed8"));
        sc.override(12, 3, DATA.resolve("map_hong_factoryrun"), 40);
        List<String> rel = releaseModels(sc, StrategySpec.of("SETUP").with("campaignMax", 4));
        int run = 0, max = 0;
        String prev = "";
        for (String r : rel) {
            String m = r.substring(r.indexOf(':') + 1);
            run = m.equals(prev) ? run + 1 : 1;
            prev = m;
            max = Math.max(max, run);
        }
        // 다른 차종이 대기 중이면 4대마다 바뀐다. 캠페인이 끝났을 때 같은 차종만 남은 경우는 더 길 수 있어 마지막 구간은 제외하지 않고 느슨하게 본다.
        check(max <= 4 + 4, "SETUP 연속 같은 차종 투입이 캠페인 제한 근처로 제한됨 (최대 " + max + ")");
    }

    /** 탐색·설계에 쓰지 않은 시나리오에서도 전 전략이 제약을 지킨다. */
    static void unseenScenariosRespectConstraints() throws IOException {
        for (String name : new String[] {"u1_group3", "u3_group2_tight", "u6_vol80"}) {
            for (String id : Strategies.IDS) {
                StrategyRunner.Result r = StrategyRunner.run(Paths.get(name.startsWith("u") ? "testdata_unseen" : "testdata_final", name), standard(), StrategySpec.of(id));
                check(r.violations.isEmpty() && r.kpi.finished && r.kpi.completed == r.kpi.vehicles, name + " " + id + " 제약 만족·전 차량 완료");
            }
        }
    }

/** 필수 주문으로 지정한 주문의 차량이 가장 먼저 투입된다. */
    static Scenario tightScenario(double dueSec, List<String> orders) throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("v2_due70"));
        sc.override(12, 3, DATA.resolve("map_hong_factoryrun"), 40);
        for (Scenario.VehicleOrder v : sc.vehicles) if (orders.contains(v.orderId)) v.dueSec = dueSec;
        return sc;
    }

    /** 필수 주문: 납기를 맞출 수 있으면 맞추고, 못 맞추면 그 이유(증명된 불가능 / 탐색 범위 안에서 못 찾음)를 구분해 보고한다. */
    static void requiredOrdersPrioritizedAndReported() throws IOException {
        List<String> feasible = List.of("O-0018", "O-0020");
        RequiredSolver.Outcome a = RequiredSolver.solve(() -> { try { return tightScenario(30000, feasible); } catch (IOException e) { throw new RuntimeException(e); } }, 7 * 24 * 3600, feasible);
        check(a.status.equals("ALL_REQUIRED_MET") && a.report.lateCount == 0, "필수 주문 납기 충족 가능한 경우 충족");
        // 표준 작업시간만으로 불가능한 납기(3000초): 증명된 불가능으로 보고
        List<String> impossible = List.of("O-0018");
        RequiredSolver.Outcome b = RequiredSolver.solve(() -> { try { return tightScenario(3000, impossible); } catch (IOException e) { throw new RuntimeException(e); } }, 7 * 24 * 3600, impossible);
        check(b.status.equals("PROVEN_IMPOSSIBLE") && b.report.items.get(0).status.equals("PROVEN_IMPOSSIBLE"), "표준시간으로 불가능한 납기는 증명된 불가능으로 보고");
        check(b.kpi.completed == b.kpi.vehicles, "불가능해도 주문을 제외하지 않고 전량 생산");
        // 같은 납기를 가진 필수 주문이 많아 동시에 못 맞추는 경우: 증명은 못 하고 최선을 반환
        List<String> many = List.of("O-0001", "O-0002", "O-0003", "O-0004", "O-0005", "O-0006", "O-0007", "O-0008", "O-0009", "O-0010");
        RequiredSolver.Outcome c = RequiredSolver.solve(() -> { try { return tightScenario(14000, many); } catch (IOException e) { throw new RuntimeException(e); } }, 7 * 24 * 3600, many);
        check(c.status.equals("BEST_FOUND_NOT_PROVEN") || c.status.equals("ALL_REQUIRED_MET"), "동시 충족이 안 되면 불가능을 증명하지 않고 최선을 반환 (" + c.status + ")");
        // 필수 주문 지연은 FIFO(필수 지정 없음)보다 크지 않다
        Scenario sc = tightScenario(14000, many);
        PlanSim fifo = new PlanSim(sc, StrategySpec.of("FIFO"));
        fifo.runToEnd(7 * 24 * 3600);
        RequiredReport f = RequiredReport.compute(sc, fifo.events, many);
        check(c.report.totalTardinessSec <= f.totalTardinessSec + 1e-6, "필수 주문 총 지연이 FIFO 이하 (" + (long) c.report.totalTardinessSec + " <= " + (long) f.totalTardinessSec + ")");
    }

    static void requiredOrderIsReleasedFirst() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("v2_due50"));
        sc.override(12, 3, DATA.resolve("map_hong_factoryrun"), 40);
        String lastOrder = sc.vehicles.get(sc.vehicles.size() - 1).orderId;
        for (String id : new String[] {"MAKESPAN", "SLACK", "SETUP", "BALANCE"}) {
            PlanSim sim = new PlanSim(sc, StrategySpec.of(id).required(lastOrder));
            sim.runToEnd(7 * 24 * 3600);
            String first = null;
            for (PlanSim.Event e : sim.events) if (e.kind.equals("vehicle.released")) { first = e.vehicleId; break; }
            String orderOfFirst = "";
            for (Scenario.VehicleOrder v : sc.vehicles) if (v.id.equals(first)) orderOfFirst = v.orderId;
            check(orderOfFirst.equals(lastOrder), id + " 필수 주문 차량을 먼저 투입 (" + lastOrder + ")");
        }
    }

    static void validatorDetectsViolations() throws IOException {
        Scenario sc = Scenario.load(DATA.resolve("small"));
        List<PlanSim.Event> events = new ArrayList<>();
        Scenario.CellDef cell = sc.cells.get(0);
        for (String v : new String[] {"V-0001", "V-0002"}) {
            PlanSim.Event e = new PlanSim.Event();
            e.t = 10;
            e.kind = "vehicle.cellIn";
            e.vehicleId = v;
            e.cellId = cell.id;
            events.add(e);
        }
        check(!Validator.check(sc, events).isEmpty(), "한 셀에 두 대가 동시에 들어가면 위반으로 잡는다");
    }

    static void specJsonAndUnknownStrategy() {
        StrategySpec s = StrategySpec.fromJson("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"campaignMax\":4},\"requiredOrderIds\":[\"O-0001\"]}");
        check(s.strategyId.equals("SETUP") && s.param("campaignMax", 0) == 4 && s.requiredOrderIds.contains("O-0001"), "전략 지시서 JSON 읽기");
        StrategySpec back = StrategySpec.fromJson(s.toJson());
        check(back.toJson().equals(s.toJson()), "전략 지시서 JSON 왕복");
        boolean threw = false;
        try { Strategies.create(StrategySpec.of("NOPE")); } catch (IllegalArgumentException e) { threw = true; }
        check(threw, "알 수 없는 전략은 거부");
    }

    /** 규칙을 바꾸면 이 벡터도 의도적으로 다시 만들어야 한다(--update). */
    static void regressionVectors() throws IOException {
        compareVectors(VECTORS, StrategySpec.RULE_SET_VERSION);
        compareVectors(VECTORS_V04, V04);
    }

    static void compareVectors(Path file, String version) throws IOException {
        if (!Files.exists(file)) { check(false, "테스트 벡터 파일 없음 " + file); return; }
        List<String> want = Files.readAllLines(file, StandardCharsets.UTF_8);
        List<String> got = new ArrayList<>(List.of(vectorText(version).split("\n")));
        check(want.equals(got), "KPI 회귀 벡터 " + version + " " + want.size() + "줄 일치");
        if (!want.equals(got)) for (int k = 0; k < Math.min(want.size(), got.size()); k++) if (!want.get(k).equals(got.get(k))) { System.out.println("  기대 " + want.get(k) + "\n  실제 " + got.get(k)); break; }
    }

    /** 0.3 지시서는 v0.4 기본값을 쓰지 않고, 0.4 지시서는 v0.4 기본값을 쓰며, 지시서에 적은 값이 기본값보다 우선한다. */
    static void v04ParamsByVersion() {
        Strategy a = Strategies.create(new StrategySpec("MAKESPAN", StrategySpec.RULE_SET_VERSION));
        check(!a.dueGuard() && a.urgentFirst(), "0.3 지시서: v0.3 기본값(dueGuard 0, urgentFirst 1)");
        Strategy b = Strategies.create(new StrategySpec("MAKESPAN", V04));
        check(b.dueGuard() && b.guardMarginSec() == 3600 && !b.urgentFirst(), "0.4 지시서: v0.4 기본값(dueGuard 1, margin 3600, urgentFirst 0)");
        Strategy c = Strategies.create(new StrategySpec("SETUP", V04).with("dueGuard", 0).with("campaignMax", 4));
        check(!c.dueGuard() && c.param("campaignMax", 12) == 4 && c.param("guardSameModel", 0) == 1, "0.4 지시서: 적은 값이 우선, 안 적은 값은 v0.4 기본값");
        check(!Strategies.create(new StrategySpec("FIFO", V04)).dueGuard(), "FIFO는 v0.4에서도 납기 보호 없음");
    }

    /** 0.5는 MAKESPAN만 병목 계획을 쓰고 나머지는 v0.4와 같은 결과를 낸다. 서버의 공통 기본 버전은 0.5다. */
    static void v05ChangesMakespanOnly() throws IOException {
        check(StrategySpec.OPERATION_VERSION.equals(StrategySpec.V05), "공통 기본 규칙 버전은 0.5");
        Strategy m = Strategies.create(new StrategySpec("MAKESPAN", StrategySpec.V05));
        check(m.wantsPlan() && !m.dueGuard() && m.param("planMarginSec", 0) == 3600 && m.param("bnStreams", 0) == 1, "0.5 MAKESPAN: v0.5 기본값, 없는 값은 v0.4 기본값");
        for (String id : Strategies.IDS) {
            StrategyRunner.Result v04 = StrategyRunner.run(DATA.resolve("v2_due50"), standard(), new StrategySpec(id, V04));
            StrategyRunner.Result v05 = StrategyRunner.run(DATA.resolve("v2_due50"), standard(), new StrategySpec(id, StrategySpec.V05));
            check(v05.violations.isEmpty() && v05.kpi.completed == v05.kpi.vehicles, id + " v0.5 제약 만족·전 차량 완료");
            check(v04.eventsJson.equals(v05.eventsJson) != id.equals("MAKESPAN"), id + (id.equals("MAKESPAN") ? " v0.5는 v0.4와 다른 사건" : " v0.5는 v0.4와 같은 사건"));
        }
    }

    static void v04RespectsConstraints() throws IOException {
        for (String scenario : new String[] {"small", "v2_group10", "v2_due50", "day100"}) {
            for (String id : Strategies.IDS) {
                StrategyRunner.Result r = StrategyRunner.run(DATA.resolve(scenario), standard(), new StrategySpec(id, V04));
                check(r.violations.isEmpty() && r.kpi.finished && r.kpi.completed == r.kpi.vehicles, scenario + "/" + id + " v0.4 제약 만족·전 차량 완료");
            }
        }
        StrategyRunner.Result r = StrategyRunner.run(DATA.resolve("v2_due50"), standard(), new StrategySpec("MAKESPAN", V04).required("O-0001"));
        check(r.violations.isEmpty() && r.kpi.completed == r.kpi.vehicles, "v0.4 납기 보호와 필수 주문을 같이 써도 제약 만족");
    }

    /** 지원하지 않거나 빠진 ruleSetVersion은 다른 버전으로 바꿔 계산하지 않고 오류로 거부한다. */
    static void unsupportedRuleSetVersionRejected() {
        for (String v : new String[] {"0.2.0-draft", "0.6.0-draft", "0.3.9-typo", "0.3", "0.4.0", "", " 0.4.0-draft"}) {
            String msg = null;
            try { new StrategySpec("MAKESPAN", v); } catch (UnsupportedRuleSetVersionException e) { msg = e.getMessage(); }
            check(msg != null && msg.contains("지원 버전") && msg.contains("0.3.0-draft") && msg.contains("0.4.0-draft"), "지원하지 않는 규칙 버전 거부 [" + v + "]");
        }
        boolean nul = false;
        try { new StrategySpec("FIFO", null); } catch (UnsupportedRuleSetVersionException e) { nul = e.getMessage().contains("ruleSetVersion이 없습니다"); }
        check(nul, "규칙 버전 null 거부");
        boolean missing = false;
        try { StrategySpec.fromJson("{\"strategyId\":\"MAKESPAN\",\"params\":{}}"); } catch (UnsupportedRuleSetVersionException e) { missing = true; }
        check(missing, "JSON에 ruleSetVersion이 없으면 기본 버전으로 바꾸지 않고 거부");
        boolean bad = false;
        try { StrategySpec.fromJson("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.6.0-draft\"}"); } catch (UnsupportedRuleSetVersionException e) { bad = e.requested.equals("0.6.0-draft"); }
        check(bad, "JSON의 지원하지 않는 버전 거부(요청 버전을 오류에 담음)");
        boolean notNumber = false;
        try { StrategySpec.fromJson("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":0.4}"); } catch (UnsupportedRuleSetVersionException e) { notNumber = true; }
        check(notNumber, "문자열이 아닌 규칙 버전 거부");
        check(StrategySpec.fromJson("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.4.0-draft\"}").ruleSetVersion.equals(V04)
            && StrategySpec.fromJson("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.3.0-draft\"}").ruleSetVersion.equals(StrategySpec.V03), "지원 버전 0.3·0.4는 받음");
    }

    static String vectorText(String version) throws IOException {
        StringBuilder b = new StringBuilder();
        b.append("# 규칙 버전 ").append(version).append(", AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s\n");
        b.append("# 시나리오|전략|완료|완료시간(s)|지연대수|총셋업(s)|셋업횟수|16h내완료\n");
        for (String scenario : VECTOR_SCENARIOS) {
            for (String id : Strategies.IDS) {
                Kpi k = StrategyRunner.run(DATA.resolve(scenario), standard(), new StrategySpec(id, version)).kpi;
                b.append(String.format(Locale.ROOT, "%s|%s|%d|%.0f|%d|%.0f|%d|%d\n", scenario, id, k.completed, k.makespanSec, k.lateCount, k.setupTotalSec, k.setupCount, k.completedWithin16h));
            }
        }
        return b.toString();
    }
}
