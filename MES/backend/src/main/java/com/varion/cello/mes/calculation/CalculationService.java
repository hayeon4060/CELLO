package com.varion.cello.mes.calculation;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Duration;
import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.UUID;

import org.springframework.beans.factory.annotation.Value;
import org.springframework.stereotype.Service;

import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.master.MasterCatalog;
import com.varion.cello.mes.plans.ProductionPlanService;

import cello.plan.ActualsLedger;
import cello.plan.GoalLimits;
import cello.plan.Strategies;
import cello.plan.MesBridge;
import cello.plan.StrategySpec;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.ObjectMapper;
import tools.jackson.databind.SerializationFeature;

@Service
public class CalculationService {
    public record Basis(long masterVersion, int planRevision, int vehicles) {}
    public record Row(String strategyId, String ruleSetVersion, Map<String, Double> params,
            List<String> requiredOrderIds, String status, Map<String, Object> kpi,
            Map<String, Object> required, List<LateOrder> late, List<String> violations, Map<String, Object> goalEvaluation) {}
    /** 이 안대로면 납기에 늦는 주문. vehicles = 늦는 차 수, maxLateSec = 가장 늦는 차가 늦는 시간. */
    public record LateOrder(String lineId, int vehicles, long maxLateSec) {}
    public record Calculation(String calcId, LocalDate planDate, OffsetDateTime calculatedAt,
            Basis basis, String inputHash, boolean outdated, List<Row> rows) {}

    /** 계산에 넣은 작업지시·레이아웃 JSON. 배포·실행이 복사해 가서 그 뒤 기준정보가 바뀌어도 그대로 쓴다. */
    public record Inputs(String workorder, String layout) {}

    private static final int KEEP_CALCULATIONS = 20; // 메모리에 두는 최근 계산 수
    private static final ZoneOffset KST = ZoneOffset.ofHours(9);
    private static final Map<String, String> TYPES = Map.of("TR", "TRIM", "CM", "MRG",
            "FX", "FLEX", "FN", "FINAL", "IN", "INSP");
    private static final Map<String, Set<String>> PARAMS = Map.of(
            "FIFO", Set.of("maxWip"),
            "MAKESPAN", Set.of("maxWip", "urgentFirst", "bnSetup", "priority", "window", "bnTarget", "acceptLongest"),
            "SLACK", Set.of("maxWip", "urgentFirst", "priority", "accept"),
            "SETUP", Set.of("maxWip", "urgentFirst", "campaignMax", "switchBy", "acceptSame", "guardSlackSec", "cellTolSec"),
            "BALANCE", Set.of("maxWip", "urgentFirst"));
    // 규칙 버전마다 더 받는 이름. Unreal(CELLOSimStrategy::Validate)과 같아야 한다. 버전을 안 보내면 공통 기본 버전(StrategySpec.OPERATION_VERSION)을 쓴다.
    private static final Map<String, Set<String>> EXTRA_PARAMS_V04 = Map.of(
            "MAKESPAN", Set.of("dueGuard", "guardMarginSec", "bnStreams", "bnCellTolSec"),
            "SETUP", Set.of("dueGuard", "guardMarginSec", "guardSameModel"),
            "BALANCE", Set.of("dueGuard", "guardMarginSec", "balanceBy", "loadTolSec", "cellSetupFirst"));
    private static final Map<String, Set<String>> EXTRA_PARAMS_V05 = Map.of(
            "MAKESPAN", Set.of("bnPlan", "planMarginSec", "planAccept"));

    private final ProductionPlanService plans;
    private final MasterCatalog master;
    private final ObjectMapper mapper;
    private final Path mapDir;
    private final Map<String, Calculation> calculations = new LinkedHashMap<>();
    private final Map<LocalDate, String> latestIds = new HashMap<>();
    // 전략별 예상 사건(docs/06 §5 형식). 배포·실행이 계획 대비 실적을 비교할 때 복사해 간다. 응답에는 넣지 않는다(크다).
    private final Map<String, String> plannedEvents = new HashMap<>();
    private final Map<String, Inputs> inputs = new HashMap<>();

    public CalculationService(ProductionPlanService plans, MasterCatalog master, ObjectMapper mapper,
            @Value("${cello.plan.map-dir}") String mapDir) {
        this.plans = plans;
        this.master = master;
        this.mapper = mapper;
        this.mapDir = Path.of(mapDir);
    }

    public synchronized Calculation calculate(LocalDate date, CalculationController.CalculateRequest request) throws IOException {
        GoalLimits limits = new GoalLimits(request == null ? null : request.limits());
        ProductionPlanService.PlanView plan = plans.plan(date);
        if (!Files.isRegularFile(mapDir.resolve("points.csv")) || !Files.isRegularFile(mapDir.resolve("edges.csv"))) {
            throw new IllegalStateException("계산기 지도 파일이 없습니다: " + mapDir);
        }
        List<StrategySpec> specs = specs(request, plan);
        Inputs input = new Inputs(inputJson(workorder(plan)), inputJson(layout()));
        String calcId = "CALC-" + UUID.randomUUID();
        Map<String, String> winnerEvents = new HashMap<>();
        @SuppressWarnings("unchecked")
        Map<String, Object> bridge = mapper.readValue(MesBridge.calculate(input.workorder(), input.layout(), mapDir,
                null, specs.stream().map(StrategySpec::toJson).toList(),
                winnerEvents::put, limits, date.atTime(6, 0).atOffset(KST)), Map.class);
        @SuppressWarnings("unchecked")
        List<Map<String, Object>> results = (List<Map<String, Object>>) bridge.get("results");
        List<Row> rows = new ArrayList<>();
        for (Map<String, Object> result : results) {
            @SuppressWarnings("unchecked")
            Map<String, Object> strategy = (Map<String, Object>) result.get("strategy");
            @SuppressWarnings("unchecked")
            Map<String, Object> kpi = (Map<String, Object>) result.get("kpi");
            @SuppressWarnings("unchecked")
            Map<String, Object> requiredReport = (Map<String, Object>) result.get("required");
            @SuppressWarnings("unchecked")
            List<String> violations = (List<String>) result.get("violations");
            @SuppressWarnings("unchecked")
            Map<String, Double> params = (Map<String, Double>) strategy.get("params");
            @SuppressWarnings("unchecked")
            List<String> requiredIds = (List<String>) strategy.get("requiredOrderIds");
            @SuppressWarnings("unchecked")
            Map<String, Object> goals = (Map<String, Object>) result.get("goalEvaluation");
            rows.add(new Row((String) strategy.get("strategyId"), (String) strategy.get("ruleSetVersion"),
                    params, requiredIds, violations.isEmpty() ? "OK" : "INVALID", kpi,
                    requiredReport, lateOrders(plan, winnerEvents.get(strategy.get("strategyId"))), violations, goals));
        }
        Calculation value = new Calculation(calcId, date, OffsetDateTime.now(KST),
                new Basis(master.version().masterVersion(), plan.revision(), plan.total().vehicles()),
                (String) bridge.get("inputHash"), false,
                List.copyOf(rows));
        winnerEvents.forEach((strategyId, events) -> plannedEvents.put(calcId + "/" + strategyId, events));
        calculations.put(value.calcId(), value);
        inputs.put(value.calcId(), input);
        latestIds.put(date, value.calcId());
        if (calculations.size() > KEEP_CALCULATIONS) forget(calculations.keySet().iterator().next());
        return value;
    }

    private List<LateOrder> lateOrders(ProductionPlanService.PlanView plan, String eventsJson) {
        Map<String, Double> doneAt = new HashMap<>();
        for (JsonNode e : mapper.readTree(eventsJson).get("events")) {
            if ("vehicle.completed".equals(e.get("kind").asString())) doneAt.put(e.get("vehicleId").asString(), e.get("t").asDouble());
        }
        List<LateOrder> late = new ArrayList<>();
        for (ProductionPlanService.PlanLine line : plan.items()) {
            double dueSec = Duration.between(plan.planDate().atTime(6, 0).atOffset(KST), dueAt(line)).getSeconds();
            List<Double> over = line.vehicles().stream().filter(doneAt::containsKey).map(v -> doneAt.get(v) - dueSec).filter(sec -> sec > 0).toList();
            if (!over.isEmpty()) late.add(new LateOrder(line.lineId(), over.size(), Math.round(Collections.max(over))));
        }
        return late;
    }

    /** 납기. ERP가 시각을 안 주면 그날 22:00이다. */
    private static OffsetDateTime dueAt(ProductionPlanService.PlanLine line) {
        return line.dueAt() == null ? line.dueDate().atTime(22, 0).atOffset(KST) : line.dueAt();
    }

    private void forget(String id) {
        calculations.remove(id);
        inputs.remove(id);
        plannedEvents.keySet().removeIf(key -> key.startsWith(id + "/"));
        latestIds.values().remove(id);
    }

    public synchronized Calculation get(String id) {
        Calculation value = calculations.get(id);
        if (value == null) throw ApiException.notFound("CALCULATION", id);
        return withOutdated(value);
    }

    public synchronized Calculation latest(LocalDate date) {
        String id = latestIds.get(date);
        if (id == null) throw ApiException.notFound("CALCULATION", date.toString());
        return get(id);
    }

    /** 계산 때 만든 전략별 예상 사건 JSON({"runId", "events":[...]}). 없으면 404. */
    public synchronized String plannedEvents(String calcId, String strategyId) {
        String events = plannedEvents.get(calcId + "/" + strategyId);
        if (events == null) throw ApiException.notFound("CALCULATION", calcId + "/" + strategyId);
        return events;
    }

    /** 키 순서를 고정한 입력 JSON. Map.of는 서버를 켤 때마다 순서가 달라져서, 그대로 쓰면 같은 입력인데 지문이 달라진다. */
    private String inputJson(Object value) {
        return mapper.writer().with(SerializationFeature.ORDER_MAP_ENTRIES_BY_KEYS).writeValueAsString(value);
    }

    /**
     * 실적 묶음(seq 순서)으로 실행 KPI를 계산한다. 예상 KPI와 같은 계산기를 쓴다.
     * 입력의 지문이 예상 KPI를 계산할 때(inputHash)와 다르면 대수와 납기가 어긋나므로 null.
     */
    public String executedKpi(Inputs input, String inputHash, String strategyJson, List<String> batches) {
        ActualsLedger ledger = MesBridge.newLedger(input.workorder(), input.layout(), mapDir, null, strategyJson);
        if (!ledger.inputHash.equals(inputHash)) return null;
        int seq = 0;
        for (String events : batches) ledger.accept(++seq, events);
        return ledger.executedKpi().toJson();
    }

    public synchronized Inputs inputs(String calcId) {
        Inputs input = inputs.get(calcId);
        if (input == null) throw ApiException.notFound("CALCULATION", calcId);
        return input;
    }

    /** 지금 계획·기준정보로 만든 입력. 입력을 저장하기 전에 만든 예전 실행에만 쓴다. */
    public Inputs currentInputs(LocalDate date) {
        return new Inputs(inputJson(workorder(plans.plan(date))), inputJson(layout()));
    }

    public Map<String, Object> layoutFor() {
        return layout();
    }

    private Calculation withOutdated(Calculation value) {
        boolean outdated = value.basis().masterVersion() != master.version().masterVersion()
                || value.basis().planRevision() != plans.plan(value.planDate()).revision();
        return new Calculation(value.calcId(), value.planDate(), value.calculatedAt(), value.basis(),
                value.inputHash(), outdated, value.rows());
    }

    private List<StrategySpec> specs(CalculationController.CalculateRequest request, ProductionPlanService.PlanView plan) {
        List<CalculationController.StrategyInput> inputs = request == null ? null : request.strategies();
        List<String> required = request == null || request.requiredOrderIds() == null
                ? List.of() : request.requiredOrderIds();
        Set<String> lineIds = new HashSet<>();
        for (ProductionPlanService.PlanLine line : plan.items()) lineIds.add(line.lineId());
        if (required.stream().anyMatch(id -> id == null || !lineIds.contains(id))) {
            throw new IllegalArgumentException("requiredOrderIds에 없는 계획 줄 번호가 있습니다");
        }
        if (inputs == null || inputs.isEmpty()) {
            inputs = Strategies.IDS.stream().map(id -> new CalculationController.StrategyInput(
                    id, StrategySpec.OPERATION_VERSION, Map.of())).toList();
        }
        List<StrategySpec> out = new ArrayList<>();
        Set<String> seen = new HashSet<>();
        for (CalculationController.StrategyInput input : inputs) {
            if (input == null || !Strategies.IDS.contains(input.strategyId()) || !seen.add(input.strategyId())) {
                throw new IllegalArgumentException("전략 ID가 없거나 중복되었습니다");
            }
            String version = input.ruleSetVersion() == null ? StrategySpec.OPERATION_VERSION : input.ruleSetVersion();
            if (!StrategySpec.SUPPORTED_VERSIONS.contains(version)) throw new IllegalArgumentException("규칙 버전이 다릅니다: " + version);
            StrategySpec spec = new StrategySpec(input.strategyId(), version);
            if (input.params() != null) {
                input.params().forEach((key, value) -> {
                    if (key == null || value == null || !Double.isFinite(value)) throw new IllegalArgumentException("전략 파라미터가 잘못되었습니다");
                    if (!knownParam(input.strategyId(), version, key)) throw new IllegalArgumentException("알 수 없는 전략 파라미터: " + key);
                    spec.with(key, value);
                });
            }
            required.forEach(spec::required);
            out.add(spec);
        }
        return out;
    }

    private static boolean knownParam(String strategyId, String version, String name) {
        if (PARAMS.get(strategyId).contains(name)) return true;
        if (StrategySpec.V03.equals(version)) return false;
        return EXTRA_PARAMS_V04.getOrDefault(strategyId, Set.of()).contains(name)
                || StrategySpec.V05.equals(version) && EXTRA_PARAMS_V05.getOrDefault(strategyId, Set.of()).contains(name);
    }

    /** Unreal에 줄 주문 풀(docs/06 §4 모양). releaseSeq는 계획 줄 순서일 뿐 지시가 아니다: 투입 순서는 Unreal이 전략으로 정한다. */
    private Map<String, Object> workorder(ProductionPlanService.PlanView plan) {
        List<Map<String, Object>> vehicles = new ArrayList<>();
        int seq = 0;
        for (ProductionPlanService.PlanLine line : plan.items()) {
            Map<String, Double> stdSec = standardTimes(line);
            OffsetDateTime dueAt = dueAt(line);
            for (String vehicleId : line.vehicles()) {
                Map<String, Object> vehicle = new LinkedHashMap<>();
                vehicle.put("vehicleId", vehicleId);
                vehicle.put("orderId", line.lineId());
                vehicle.put("model", line.model());
                vehicle.put("options", line.options());
                vehicle.put("releaseSeq", ++seq);
                vehicle.put("releaseAt", 0);
                vehicle.put("dueAt", DateTimeFormatter.ISO_OFFSET_DATE_TIME.format(dueAt)); // toString()은 0초를 빼서 Unreal이 납기를 못 읽는다
                vehicle.put("stdSec", stdSec);
                vehicles.add(vehicle);
            }
        }
        return Map.of("runId", "CALC-" + plan.planDate(), "startAt", plan.planDate() + "T06:00:00+09:00",
                "stepSec", 1, "agvCount", master.operation().agvCount(), "variation", Map.of("workTimePct", 0),
                "bufferSize", bufferSizes(), "vehicles", vehicles);
    }

    private Map<String, Double> standardTimes(ProductionPlanService.PlanLine line) {
        Map<String, Double> times = new LinkedHashMap<>();
        for (MasterCatalog.BaseTime base : master.stdTimes().base()) {
            if (base.model().equals(line.model())) times.put(TYPES.get(base.cellType()), (double) base.sec());
        }
        for (String option : line.options()) {
            for (String type : TYPES.keySet()) {
                MasterCatalog.OptionAdd selected = null;
                for (MasterCatalog.OptionAdd add : master.stdTimes().optionAdd()) {
                    if (!option.equals(add.option()) || !type.equals(add.cellType())) continue;
                    if (line.model().equals(add.model())) { selected = add; break; }
                    if (add.model() == null) selected = add;
                }
                if (selected != null) times.merge(TYPES.get(type), (double) selected.sec(), Double::sum);
            }
        }
        return times;
    }

    private Map<String, Integer> bufferSizes() {
        Map<String, Integer> sizes = new LinkedHashMap<>();
        for (MasterCatalog.CellType type : master.cellTypes()) sizes.put(TYPES.get(type.cellType()), type.defaultBuffer());
        return sizes;
    }

    private Map<String, Object> layout() {
        List<Map<String, String>> cells = new ArrayList<>();
        Map<String, List<String>> flow = new LinkedHashMap<>();
        Map<String, Object> models = new LinkedHashMap<>();
        Map<String, Object> setup = new LinkedHashMap<>();
        for (MasterCatalog.CellType type : master.cellTypes()) {
            String code = TYPES.get(type.cellType());
            for (int i = 1; i <= type.count(); i++) cells.add(Map.of("cellId", code + "-%02d".formatted(i), "type", code));
            setup.put(code, Map.of("samePowertrain", type.setup().samePowertrainSec() / 60.0,
                    "otherPowertrain", type.setup().diffPowertrainSec() / 60.0));
        }
        for (MasterCatalog.Model model : master.models()) {
            flow.put(model.model(), model.processFlow().stream().map(TYPES::get).toList());
            Map<String, Double> workMin = new LinkedHashMap<>();
            for (MasterCatalog.BaseTime base : master.stdTimes().base()) {
                if (base.model().equals(model.model())) workMin.put(TYPES.get(base.cellType()), base.sec() / 60.0);
            }
            models.put(model.model(), Map.of("powertrain", model.powertrain(), "workMin", workMin));
        }
        Map<String, Object> layout = new LinkedHashMap<>();
        layout.put("cells", cells);
        layout.put("processFlow", flow);
        layout.put("models", models);
        layout.put("setupRules", setup);
        layout.put("travelTimeSec", 60);
        layout.put("agvSpeedCmPerSec", master.operation().agvSpeedMps() * 100);
        return layout;
    }
}
