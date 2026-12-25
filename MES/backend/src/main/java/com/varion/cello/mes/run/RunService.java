package com.varion.cello.mes.run;

import java.sql.Date;
import java.sql.ResultSet;
import java.sql.SQLException;
import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.http.HttpStatus;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

import com.varion.cello.mes.calculation.CalculationService;
import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.common.AfterCommitNotifications;
import com.varion.cello.mes.common.KstTime;
import com.varion.cello.mes.master.MasterCatalog;
import com.varion.cello.mes.plans.ProductionPlanService;

import tools.jackson.databind.JsonNode;
import tools.jackson.databind.ObjectMapper;

/**
 * 배포 → 운영 실행(또는 미리보기) → Unreal 실적 → 대시보드·통계.
 * 계산 결과는 메모리에만 있으므로, 배포·실행을 만들 때 예상 KPI·예상 사건·차량 목록을 DB로 복사해 둔다.
 */
@Service
public class RunService {
	private static final Logger log = LoggerFactory.getLogger(RunService.class);
	static final ZoneOffset KST = ZoneOffset.ofHours(9);
	static final double SHIFT_SEC = 16 * 3600; // 06:00 시작, 22:00 마감
	private static final double BEHIND_SEC = 600; // 계획보다 이만큼 늦으면 알린다
	static final Map<String, String> LABEL = Map.of("FIFO", "FIFO 기준안", "MAKESPAN", "생산성 최대",
			"SLACK", "납기 여유 최대", "SETUP", "공정 전환 최소", "BALANCE", "자원 부하 균형");
	private static final List<String> ACTIVE = List.of("READY", "RUNNING", "PAUSED");

	public record Deployment(String deploymentId, String calcId, String strategyId, String label, String ruleSetVersion,
			Map<String, Object> params, List<String> requiredOrderIds, LocalDate planDate, OffsetDateTime deployedAt,
			String deployedBy, String method, Integer approvedLateCount) {}

	/** 실행 한 건(운영 또는 미리보기). JSON 열은 필요할 때 읽는다. */
	record Run(String runId, String kind, String operationId, String deploymentId, String calcId, LocalDate planDate,
			String strategyId, String ruleSetVersion, String paramsJson, String requiredJson, String expectedKpiJson,
			String executedKpiJson, String planEventsJson, String vehiclesJson, String status, String stopReason, OffsetDateTime createdAt,
			OffsetDateTime startedAt, OffsetDateTime endedAt, double speed, double lastT, int lastSeq,
			OffsetDateTime lastReportAt) {}

	/** 계획의 차 한 대. 계산 때의 계획 줄에서 만든다. */
	record Vehicle(String vehicleId, String lineId, String model, String dueAt) {}

	private final JdbcTemplate jdbc;
	private final CalculationService calcs;
	private final ProductionPlanService plans;
	private final AfterCommitNotifications notifications;
	private final ObjectMapper mapper;

	public RunService(JdbcTemplate jdbc, CalculationService calcs, ProductionPlanService plans,
			AfterCommitNotifications notifications, ObjectMapper mapper) {
		this.jdbc = jdbc;
		this.calcs = calcs;
		this.plans = plans;
		this.notifications = notifications;
		this.mapper = mapper;
	}

	// ── 배포 ─────────────────────────────────────────────

	/** approved = 납기에 늦는 차가 있는 안을 사람이 알고 승인했다. */
	public record DeployRequest(String calcId, String strategyId, String ruleSetVersion, Map<String, Object> params,
			List<String> requiredOrderIds, Boolean approved) {}

	@Transactional
	public synchronized Deployment deploy(LocalDate planDate, DeployRequest req, String actor) {
		return deploy(planDate, req, actor, "MANUAL");
	}

	/** 선택 마감 자동 배포. 승인할 사람이 없으므로 납기에 늦는 안은 APPROVAL_REQUIRED로 거절된다. 계산하는 사이 사람이 배포했으면 그대로 두고 null. */
	@Transactional
	public synchronized Deployment autoDeploy(LocalDate planDate, String calcId, String strategyId) {
		if (!deployments(planDate).isEmpty()) return null;
		return deploy(planDate, new DeployRequest(calcId, strategyId, null, null, null, false), "AUTO", "AUTO");
	}

	private Deployment deploy(LocalDate planDate, DeployRequest req, String actor, String method) {
		if (req == null || req.calcId() == null || req.strategyId() == null) {
			throw new IllegalArgumentException("calcId와 strategyId는 필수입니다");
		}
		if (activeRun("OPERATION") != null) throw ApiException.invalidState("오늘 운영이 이미 시작돼서 배포를 바꿀 수 없어요");
		CalculationService.Calculation calc = calcs.get(req.calcId());
		if (!calc.planDate().equals(planDate)) throw new IllegalArgumentException("계산 결과의 생산일이 다릅니다");
		if (calc.outdated()) throw new ApiException(HttpStatus.CONFLICT, "OUTDATED", "계산 뒤에 계획이나 기준정보가 바뀌었어요. 다시 계산해 주세요");
		CalculationService.Row row = calc.rows().stream().filter(r -> r.strategyId().equals(req.strategyId()))
				.findFirst().orElseThrow(() -> new IllegalArgumentException("계산에 없는 전략이에요: " + req.strategyId()));
		if (!"OK".equals(row.status())) throw ApiException.invalidState("규칙 위반이 있는 전략은 배포할 수 없어요");
		// 배포 값은 계산 결과 줄이 기준이다. 요청이 다른 값을 보내면 거절한다(계산 안 한 파라미터로 운영하지 않게)
		if (req.ruleSetVersion() != null && !req.ruleSetVersion().equals(row.ruleSetVersion())) {
			throw new IllegalArgumentException("규칙 버전이 계산 결과와 다릅니다");
		}
		int late = ((Number) row.kpi().get("lateCount")).intValue();
		if (late > 0 && !Boolean.TRUE.equals(req.approved())) {
			throw new ApiException(HttpStatus.CONFLICT, "APPROVAL_REQUIRED", "납기에 늦는 차가 " + late + "대 있어서 승인이 필요해요");
		}
		CalculationService.Inputs input = calcs.inputs(calc.calcId());
		String id = nextId("DP", "deployment", "deployment_id", planDate);
		OffsetDateTime now = OffsetDateTime.now(KST);
		jdbc.update("INSERT INTO deployment(deployment_id, plan_date, calc_id, strategy_id, rule_set_version, params_json, "
				+ "required_order_ids_json, expected_kpi_json, plan_events_json, vehicles_json, master_version, plan_revision, "
				+ "deployed_at, deployed_by, method, calculated_at, input_hash, workorder_json, layout_json, approved_late_count) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
				id, Date.valueOf(planDate), calc.calcId(), row.strategyId(), row.ruleSetVersion(), json(row.params()),
				json(row.requiredOrderIds()), json(row.kpi()), calcs.plannedEvents(calc.calcId(), row.strategyId()),
				json(vehicles(planDate)), calc.basis().masterVersion(), calc.basis().planRevision(), now, actor, method,
				calc.calculatedAt(), calc.inputHash(), input.workorder(), input.layout(), late > 0 ? late : null);
		Deployment d = deployment(id);
		notifications.send("/topic/operations/current", Map.of("deploymentId", id));
		return d;
	}

	public List<Deployment> deployments(LocalDate planDate) {
		return jdbc.query("SELECT * FROM deployment WHERE plan_date = ? ORDER BY deployed_at", this::deploymentRow,
				Date.valueOf(planDate));
	}

	Deployment deployment(String id) {
		List<Deployment> rows = jdbc.query("SELECT * FROM deployment WHERE deployment_id = ?", this::deploymentRow, id);
		if (rows.isEmpty()) throw ApiException.notFound("DEPLOYMENT", id);
		return rows.getFirst();
	}

	private Deployment latestDeployment(LocalDate planDate) {
		List<Deployment> all = deployments(planDate);
		return all.isEmpty() ? null : all.getLast();
	}

	private List<Vehicle> vehicles(LocalDate planDate) {
		List<Vehicle> out = new ArrayList<>();
		for (ProductionPlanService.PlanLine line : plans.plan(planDate).items()) {
			String due = (line.dueAt() == null ? line.dueDate().atTime(22, 0).atOffset(KST) : line.dueAt()).toString();
			for (String v : line.vehicles()) out.add(new Vehicle(v, line.lineId(), line.model(), due));
		}
		return out;
	}

	// ── 실행 만들기 (운영 / 미리보기) ────────────────────

	@Transactional
	public synchronized Map<String, Object> startOperation(String deploymentId) {
		if (deploymentId == null) throw new IllegalArgumentException("deploymentId는 필수입니다");
		Deployment d = deployment(deploymentId);
		Deployment latest = latestDeployment(d.planDate());
		if (!latest.deploymentId().equals(deploymentId)) throw ApiException.invalidState("가장 최근에 배포된 안만 운영할 수 있어요");
		if (activeRun("OPERATION") != null) throw ApiException.busy("이미 운영 중이에요");
		Map<String, Object> dep = jdbc.queryForMap("SELECT * FROM deployment WHERE deployment_id = ?", deploymentId);
		// 운영이 시작되면 미리보기는 끝낸다(Unreal 공장은 하나)
		jdbc.update("UPDATE sim_run SET status = 'STOPPED', stop_reason = 'OPERATION_STARTED', ended_at = ? "
				+ "WHERE kind = 'PREVIEW' AND status IN ('READY','RUNNING','PAUSED')", OffsetDateTime.now(KST));
		String runId = nextId("R", "sim_run", "run_id", d.planDate());
		String opId = nextId("OP", "sim_run", "operation_id", d.planDate());
		insertRun(runId, "OPERATION", opId, deploymentId, (String) dep.get("calc_id"), d.planDate(), d.strategyId(),
				d.ruleSetVersion(), (String) dep.get("params_json"), (String) dep.get("required_order_ids_json"),
				(String) dep.get("expected_kpi_json"), (String) dep.get("plan_events_json"), (String) dep.get("vehicles_json"),
				dep.get("calculated_at"), (String) dep.get("input_hash"),
				new CalculationService.Inputs((String) dep.get("workorder_json"), (String) dep.get("layout_json")));
		// 운영은 처음부터 다시 만든다. 앞서 중지한 운영의 진행이 남지 않게 비운다
		jdbc.update("UPDATE production_plan_line SET completed = 0, status = 'PLANNED' WHERE plan_date = ?", Date.valueOf(d.planDate()));
		notifications.send("/topic/operations/current", Map.of("runId", runId, "status", "READY"));
		publishActive(runId, "OPERATION", "READY");
		return Map.of("operationId", opId, "runId", runId, "deploymentId", deploymentId, "status", "READY");
	}

	public record PreviewRequest(String calcId, String strategyId, String ruleSetVersion, Map<String, Object> params,
			List<String> requiredOrderIds) {}

	@Transactional
	public synchronized Map<String, Object> startPreview(PreviewRequest req) {
		if (req == null || req.calcId() == null || req.strategyId() == null) {
			throw new IllegalArgumentException("calcId와 strategyId는 필수입니다");
		}
		if (activeRun("OPERATION") != null) throw ApiException.busy("Unreal이 운영 실행 중이라 미리보기를 할 수 없어요");
		CalculationService.Calculation calc = calcs.get(req.calcId());
		if (calc.outdated()) throw new ApiException(HttpStatus.CONFLICT, "OUTDATED", "계산 뒤에 계획이나 기준정보가 바뀌었어요. 다시 계산해 주세요");
		CalculationService.Row row = calc.rows().stream().filter(r -> r.strategyId().equals(req.strategyId()))
				.findFirst().orElseThrow(() -> new IllegalArgumentException("계산에 없는 전략이에요: " + req.strategyId()));
		// 새 미리보기를 열면 이전 미리보기는 끝낸다
		jdbc.update("UPDATE sim_run SET status = 'STOPPED', stop_reason = 'REPLACED', ended_at = ? "
				+ "WHERE kind = 'PREVIEW' AND status IN ('READY','RUNNING','PAUSED')", OffsetDateTime.now(KST));
		String runId = nextId("R", "sim_run", "run_id", calc.planDate());
		insertRun(runId, "PREVIEW", null, null, calc.calcId(), calc.planDate(), row.strategyId(), row.ruleSetVersion(),
				json(row.params()), json(row.requiredOrderIds()), json(row.kpi()),
				calcs.plannedEvents(calc.calcId(), row.strategyId()), json(vehicles(calc.planDate())),
				calc.calculatedAt(), calc.inputHash(), calcs.inputs(calc.calcId()));
		Run run = run(runId);
		Map<String, Object> out = new LinkedHashMap<>();
		out.put("previewId", runId);
		out.put("runId", runId);
		out.put("status", "READY");
		out.put("live", previewLive(run));
		publishActive(runId, "PREVIEW", "READY");
		return out;
	}

	private void insertRun(String runId, String kind, String opId, String deploymentId, String calcId, LocalDate date,
			String strategyId, String version, String params, String required, String kpi, String events, String vehicles,
			Object calculatedAt, String inputHash, CalculationService.Inputs input) {
		jdbc.update("INSERT INTO sim_run(workorder_json, layout_json, run_id, kind, operation_id, deployment_id, calc_id, plan_date, strategy_id, "
				+ "rule_set_version, params_json, required_order_ids_json, expected_kpi_json, plan_events_json, vehicles_json, "
				+ "status, created_at, calculated_at, input_hash) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,'READY',?,?,?)", input.workorder(), input.layout(), runId, kind, opId, deploymentId, calcId,
				Date.valueOf(date), strategyId, version, params, required, kpi, events, vehicles, OffsetDateTime.now(KST),
				calculatedAt, inputHash);
	}

	@Transactional
	public synchronized Map<String, Object> stopOperation(String operationId) {
		Run run = runByOperation(operationId);
		if (!ACTIVE.contains(run.status())) throw ApiException.invalidState("운영 중이 아니에요");
		finish(run, "STOPPED", "USER");
		notifications.send("/topic/operations/current", Map.of("runId", run.runId(), "status", "STOPPED"));
		publishActive(run.runId(), "OPERATION", "STOPPED");
		return Map.of("status", "STOPPED", "notCompleted", notCompleted(run));
	}

	public Map<String, Object> stopPreview(String operationId) {
		Run run = runByOperation(operationId);
		RunEvents.Summary s = summary(run);
		List<Vehicle> vehicles = vehicles(run);
		long lines = vehicles.stream().filter(v -> !s.completedAt.containsKey(v.vehicleId())).map(Vehicle::lineId).distinct().count();
		return Map.of("notCompleted", notCompleted(run), "lines", lines);
	}

	private int notCompleted(Run run) {
		return vehicles(run).size() - summary(run).completedAt.size();
	}

	// ── Unreal 쪽 ────────────────────────────────────────

	/** Unreal이 지금 돌릴 실행. 운영이 미리보기보다 우선. 없으면 null. */
	public Map<String, Object> active() {
		Run run = activeRun("OPERATION");
		if (run == null) run = activeRun("PREVIEW");
		return run == null ? null : instruction(run);
	}

	public Map<String, Object> instruction(Run run) {
		Map<String, Object> strategy = new LinkedHashMap<>();
		strategy.put("strategyId", run.strategyId());
		strategy.put("ruleSetVersion", run.ruleSetVersion());
		strategy.put("params", read(run.paramsJson()));
		strategy.put("requiredOrderIds", read(run.requiredJson()));
		Map<String, Object> out = new LinkedHashMap<>();
		out.put("runId", run.runId());
		out.put("kind", run.kind());
		out.put("status", run.status());
		out.put("planDate", run.planDate().toString());
		out.put("startAt", run.planDate() + "T06:00:00+09:00");
		out.put("strategy", strategy);
		out.put("workOrdersUrl", "/api/runs/" + run.runId() + "/work-orders");
		out.put("layoutUrl", "/api/runs/" + run.runId() + "/layout");
		return out;
	}

	/** 실행을 만들 때 저장한 계산 입력. 저장하기 전에 만든 예전 실행이면 지금 값. */
	private CalculationService.Inputs inputs(Run run) {
		return jdbc.queryForObject("SELECT workorder_json, layout_json FROM sim_run WHERE run_id = ?", (rs, i) -> rs.getString(1) == null
				? calcs.currentInputs(run.planDate()) : new CalculationService.Inputs(rs.getString(1), rs.getString(2)), run.runId());
	}

	@SuppressWarnings("unchecked")
	public Map<String, Object> workOrders(String runId) {
		Run run = run(runId);
		Map<String, Object> out = new LinkedHashMap<>((Map<String, Object>) read(inputs(run).workorder()));
		out.put("runId", runId);
		out.put("strategy", instruction(run).get("strategy"));
		return out;
	}

	@SuppressWarnings("unchecked")
	public Map<String, Object> layout(String runId) {
		return (Map<String, Object>) read(inputs(run(runId)).layout());
	}

	@Transactional
	public synchronized Map<String, Object> started(String runId) {
		Run run = run(runId);
		if (!"READY".equals(run.status()) && !"RUNNING".equals(run.status())) {
			throw ApiException.invalidState("시작할 수 없는 실행이에요: " + run.status());
		}
		jdbc.update("UPDATE sim_run SET status = 'RUNNING', started_at = COALESCE(started_at, ?), last_report_at = ? WHERE run_id = ?",
				OffsetDateTime.now(KST), OffsetDateTime.now(KST), runId);
		publish(run(runId), !"RUNNING".equals(run.status()));
		return Map.of("runId", runId, "status", "RUNNING");
	}

	public record ActualsBatch(Integer seq, JsonNode events, Double speed, Boolean paused) {}

	/** 실적 묶음. 같은 seq는 무시(DUPLICATE). 빠진 seq가 있으면 missing으로 알려 다시 보내게 한다. */
	@Transactional
	public synchronized Map<String, Object> actuals(String runId, ActualsBatch batch) {
		if (batch == null || batch.seq() == null || batch.seq() < 1 || batch.events() == null || !batch.events().isArray()) {
			throw new IllegalArgumentException("seq(1 이상)와 events 배열은 필수입니다");
		}
		Run run = run(runId);
		// 재전송은 실행이 끝난 뒤에 와도 안전하게 무시한다
		Integer dup = jdbc.queryForObject("SELECT COUNT(*) FROM run_batch WHERE run_id = ? AND seq = ?", Integer.class, runId, batch.seq());
		if (dup != null && dup > 0) return Map.of("result", "DUPLICATE", "missing", missing(runId));
		if (!ACTIVE.contains(run.status())) throw ApiException.invalidState("끝난 실행에는 실적을 받을 수 없어요: " + run.status());
		OffsetDateTime now = OffsetDateTime.now(KST);
		jdbc.update("INSERT INTO run_batch(run_id, seq, received_at, events_json) VALUES (?,?,?,?)", runId, batch.seq(), now,
				batch.events().toString());
		double lastT = run.lastT();
		for (RunEvents.Ev e : RunEvents.parse(batch.events())) lastT = Math.max(lastT, e.t());
		String status = Boolean.TRUE.equals(batch.paused()) ? "PAUSED" : "RUNNING";
		// 위에서 상태를 읽은 뒤에 운영 중지가 먼저 저장됐을 수 있다. 그때 다시 운영 중으로 되돌리지 않는다
		int updatedRows = jdbc.update("UPDATE sim_run SET status = ?, started_at = COALESCE(started_at, ?), last_t = ?, "
				+ "last_seq = GREATEST(last_seq, ?), last_report_at = ?, speed = COALESCE(?, speed) "
				+ "WHERE run_id = ? AND status IN ('READY','RUNNING','PAUSED')",
				status, now, lastT, batch.seq(), now, batch.speed(), runId);
		if (updatedRows == 0) throw ApiException.invalidState("끝난 실행에는 실적을 받을 수 없어요: " + run(runId).status());
		Run updated = run(runId);
		RunEvents.Summary s = summary(updated);
		if ("OPERATION".equals(run.kind())) syncPlanProgress(updated, s);
		// 마지막 차 출고 = 자동 완료. 빠진 묶음이 있으면 다 받을 때까지 기다린다
		if (s.completedAt.size() >= vehicles(updated).size() && missing(runId).isEmpty()) finish(updated, "COMPLETED", null);
		Run finalRun = run(runId);
		publish(finalRun, !finalRun.status().equals(run.status()));
		return Map.of("result", "ACCEPTED", "missing", missing(runId));
	}

	public record CompleteRequest(String status, Double endT, Integer lastSeq) {}

	@Transactional
	public synchronized Map<String, Object> complete(String runId, CompleteRequest req) {
		Run run = run(runId);
		String status = req == null || req.status() == null ? "completed" : req.status();
		String mapped = switch (status) {
			case "completed" -> "COMPLETED";
			case "aborted" -> "STOPPED";
			case "failed" -> "FAILED";
			default -> throw new IllegalArgumentException("status는 completed/aborted/failed 중 하나예요");
		};
		List<Integer> missing = missing(runId);
		if (req != null && req.lastSeq() != null) {
			for (int i = run.lastSeq() + 1; i <= req.lastSeq(); i++) missing.add(i);
		}
		if (!missing.isEmpty()) return Map.of("result", "GAP", "missing", missing); // 다 받기 전에는 닫지 않는다
		if (ACTIVE.contains(run.status())) finish(run, mapped, "aborted".equals(status) ? "UNREAL_ABORTED" : null);
		publish(run(runId), ACTIVE.contains(run.status()));
		return Map.of("result", "ACCEPTED", "status", run(runId).status());
	}

	public Object planEvents(String runId) {
		return read(run(runId).planEventsJson());
	}

	public List<Map<String, Object>> storedActuals(String runId) {
		run(runId);
		return jdbc.query("SELECT seq, events_json FROM run_batch WHERE run_id = ? ORDER BY seq", (rs, i) -> {
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("seq", rs.getInt(1));
			m.put("events", read(rs.getString(2)));
			return m;
		}, runId);
	}

	private void finish(Run run, String status, String reason) {
		jdbc.update("UPDATE sim_run SET status = ?, stop_reason = ?, ended_at = ? WHERE run_id = ?", status, reason,
				OffsetDateTime.now(KST), run.runId());
		saveExecutedKpi(run);
	}

	/** 실행 KPI를 남긴다. 계산이 안 돼도 실행 종료는 막지 않는다(원본 사건은 run_batch에 있어 다시 계산할 수 있다). */
	private void saveExecutedKpi(Run run) {
		try {
			// 중간에 중지하면 빠진 묶음이 있을 수 있다. 그 앞까지만 쓴다
			List<Integer> missing = missing(run.runId());
			List<String> batches = jdbc.queryForList("SELECT events_json FROM run_batch WHERE run_id = ? AND seq < ? ORDER BY seq",
					String.class, run.runId(), missing.isEmpty() ? Integer.MAX_VALUE : missing.get(0));
			if (batches.isEmpty()) return; // 실적이 없으면 KPI도 없다
			String inputHash = jdbc.queryForObject("SELECT input_hash FROM sim_run WHERE run_id = ?", String.class, run.runId());
			String kpi = calcs.executedKpi(inputs(run), inputHash, json(instruction(run).get("strategy")), batches);
			if (kpi == null) {
				log.warn("계산 뒤에 계획이나 기준정보가 바뀌어 실행 KPI를 저장하지 않습니다: {}", run.runId());
				return;
			}
			jdbc.update("UPDATE sim_run SET executed_kpi_json = ? WHERE run_id = ?", kpi, run.runId());
		} catch (RuntimeException e) {
			log.warn("실행 KPI를 계산하지 못했습니다: {}", run.runId(), e);
		}
	}

	private List<Integer> missing(String runId) {
		List<Integer> seqs = jdbc.queryForList("SELECT seq FROM run_batch WHERE run_id = ? ORDER BY seq", Integer.class, runId);
		List<Integer> out = new ArrayList<>();
		int expect = 1;
		for (int s : seqs) {
			while (expect < s) out.add(expect++);
			expect = s + 1;
		}
		return out;
	}

	/** 생산계획 화면의 진행(출고 대수)을 운영 실적에 맞춘다. */
	private void syncPlanProgress(Run run, RunEvents.Summary s) {
		Map<String, int[]> perLine = new LinkedHashMap<>(); // lineId → [완료, 투입]
		for (Vehicle v : vehicles(run)) {
			int[] c = perLine.computeIfAbsent(v.lineId(), k -> new int[2]);
			if (s.completedAt.containsKey(v.vehicleId())) c[0]++;
			if (s.releasedAt.containsKey(v.vehicleId())) c[1]++;
		}
		Map<String, Integer> qty = new HashMap<>();
		for (Vehicle v : vehicles(run)) qty.merge(v.lineId(), 1, Integer::sum);
		perLine.forEach((line, c) -> {
			String status = c[0] >= qty.get(line) ? "DONE" : c[1] > 0 ? "IN_PRODUCTION" : "PLANNED";
			jdbc.update("UPDATE production_plan_line SET completed = ?, status = ? WHERE plan_date = ? AND line_id = ?",
					c[0], status, Date.valueOf(run.planDate()), line);
		});
	}

	private void publish(Run run, boolean activeChanged) {
		RunEvents.Summary s = summary(run);
		Map<String, Object> kpi = Map.of("t", s.lastT, "completed", s.completedAt.size(), "status", run.status());
		notifications.send("/topic/runs/" + run.runId() + "/kpi", kpi);
		if ("OPERATION".equals(run.kind())) {
			notifications.send("/topic/operations/current", Map.of("runId", run.runId(), "status", run.status()));
		} else {
			notifications.send("/topic/previews/" + run.runId(), Map.of("live", previewLive(run)));
		}
		if (activeChanged) publishActive(run.runId(), run.kind(), run.status());
	}

	private void publishActive(String runId, String kind, String status) {
		// This is an invalidation hint. Unreal fetches /api/runs/active for the authoritative state.
		notifications.send("/topic/runs/active", Map.of("runId", runId, "kind", kind, "status", status));
	}

	// ── 화면 조회 ────────────────────────────────────────

	public Map<String, Object> operationState() {
		Run op = activeRun("OPERATION");
		if (op != null) return state(op.status(), null);
		Run last = lastRun("OPERATION", null);
		Deployment d = latestDeploymentAny();
		if (d != null && (last == null || last.createdAt().isBefore(d.deployedAt()))) return state("IDLE", "READY");
		if (last != null && "STOPPED".equals(last.status())) return state("IDLE", "LAST_STOPPED");
		if (last != null && "FAILED".equals(last.status())) return state("START_FAILED", "LAST_FAILED");
		if (last != null && "COMPLETED".equals(last.status())) return state("IDLE", "LAST_COMPLETED");
		return state("IDLE", "NO_DEPLOYED_PLAN");
	}

	private static Map<String, Object> state(String state, String reason) {
		Map<String, Object> m = new HashMap<>();
		m.put("state", state);
		m.put("reason", reason);
		return m;
	}

	public Map<String, Object> current() {
		Map<String, Object> out = new LinkedHashMap<>(operationState());
		Run op = activeRun("OPERATION");
		out.put("operation", op == null ? null : Map.of("operationId", op.operationId(), "runId", op.runId(),
				"deploymentId", op.deploymentId(), "status", op.status()));
		return out;
	}

	public Map<String, Object> dashboard(MasterCatalog.Operation config, OffsetDateTime now) {
		Run op = activeRun("OPERATION");
		Run today = op != null ? null : todayRecord(now);
		Deployment d = today != null ? latestDeployment(today.planDate()) : latestDeploymentAny();
		LocalDate planDate = op != null ? op.planDate() : d != null ? d.planDate() : LocalDate.now(KST);
		Map<String, Object> pipeline = new LinkedHashMap<>();
		pipeline.put("planDate", planDate.toString());
		pipeline.put("deployment", d != null && d.planDate().equals(planDate) ? d : null);
		Map<String, Object> out = new LinkedHashMap<>();
		out.put("pipeline", pipeline);
		out.put("operationState", operationState());
		RunEvents.Summary s = op == null ? null : summary(op);
		out.put("operation", op == null ? null : live(op, s, forecast(op, s), config));
		// 끝난 기록이라 마지막 완료는 예측하지 않고 실제로 끝난 시각을 쓴다
		out.put("today", today == null ? null : live(today, summaryAt(today, now), forecast(today, summary(today)), config));
		out.put("last", op == null && today == null && "LAST_COMPLETED".equals(operationState().get("reason")) ? lastResult() : null);
		return out;
	}

	/** 마지막으로 끝까지 돌린 운영의 결과. 생산일이 지나 today로 못 보여 줄 때 쓴다. */
	private Map<String, Object> lastResult() {
		Run run = lastRun("OPERATION", null);
		RunEvents.Summary s = summary(run);
		Forecast f = forecast(run, s);
		Map<String, Object> m = new LinkedHashMap<>();
		m.put("runId", run.runId());
		m.put("planDate", run.planDate().toString());
		m.put("completed", s.completedAt.size());
		m.put("total", vehicles(run).size());
		m.put("lastCompleteAt", hm(f.projectedLast));
		m.put("planLastCompleteAt", hm(f.planLast));
		m.put("overLimitCount", f.overLimit);
		return m;
	}

	// ── 오늘 지금 시각의 공장 (끝난 실행 기록을 실제 시계에 맞춰 본다) ──

	/** 공장의 하루는 06:00에 시작한다. 자정을 넘긴 연장 생산은 전날 계획이다. */
	private static LocalDate productionDay(OffsetDateTime now) {
		return now.withOffsetSameInstant(KST).minusHours(6).toLocalDate();
	}

	/**
	 * 오늘 배포안을 끝까지 돌린 기록. 배포안으로 돌린 운영이 먼저고, 없으면 같은 안을 시험한 미리보기를 쓴다.
	 * 가장 먼저 끝난 것을 써서, 스케줄 화면에서 또 돌려도 대시보드가 바뀌지 않는다. 배포안이 없으면 null.
	 */
	private Run todayRecord(OffsetDateTime now) {
		return completedRecord(latestDeployment(productionDay(now)));
	}

	private Run completedRecord(Deployment d) {
		if (d == null) return null;
		Object vehicles = read(jdbc.queryForObject("SELECT vehicles_json FROM deployment WHERE deployment_id = ?", String.class, d.deploymentId()));
		return jdbc.query("SELECT * FROM sim_run WHERE plan_date = ? AND strategy_id = ? AND rule_set_version = ? AND status = 'COMPLETED' "
				+ "AND (kind = 'PREVIEW' OR deployment_id = ?) ORDER BY kind, ended_at DESC", this::runRow,
				Date.valueOf(d.planDate()), d.strategyId(), d.ruleSetVersion(), d.deploymentId()).stream()
				.filter(r -> read(r.paramsJson()).equals(d.params()) && read(r.requiredJson()).equals(d.requiredOrderIds())
						&& read(r.vehiclesJson()).equals(vehicles))
				.findFirst().orElse(null);
	}

	private RunEvents.Summary summaryAt(Run run, OffsetDateTime now) {
		double t = java.time.Duration.between(run.planDate().atTime(6, 0).atOffset(KST), now).getSeconds();
		RunEvents.Summary s = RunEvents.summarize(events(run).stream().filter(e -> e.t() <= t).toList());
		s.lastT = Math.min(t, run.lastT()); // 다 끝난 뒤에는 끝난 시각에 멈춘다
		if (t >= run.lastT()) s.moves.clear(); // 빈 차 복귀 보고는 완료 뒤에 끊긴다
		return s;
	}

	private Map<String, Object> live(Run run, RunEvents.Summary s, Forecast f, MasterCatalog.Operation config) {
		List<Vehicle> vehicles = vehicles(run);
		Map<String, Double> util = s.cellUtil();
		List<Map<String, Object>> cells = new ArrayList<>();
		String bottleneck = null;
		double top = -1;
		for (var e : s.cells.entrySet()) {
			RunEvents.Cell c = e.getValue();
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("cellId", e.getKey());
			m.put("state", c.state);
			m.put("queue", c.queue);
			m.put("util", round2(util.get(e.getKey())));
			m.put("vehicleId", c.vehicleId);
			m.put("remainingSec", "WORKING".equals(c.state) && !c.inSetup
					? Math.max(0, Math.round(c.expectedEnd - s.lastT + s.downtime.ongoing(e.getKey(), s.lastT))) : 0);
			cells.add(m);
			if (util.get(e.getKey()) > top) { top = util.get(e.getKey()); bottleneck = e.getKey(); }
		}
		List<Map<String, Object>> agvs = new ArrayList<>();
		s.moves.forEach((id, move) -> {
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("agvId", id);
			m.put("vehicleId", move.vehicleId());
			m.put("from", move.from());
			m.put("to", move.to());
			// shortcut: 정체로 늦어지는 건 빼고 거리·속도로만 본 진행률이다. 화면의 점 위치에만 쓴다
			m.put("progress", round2(Math.min(1, (s.lastT - move.startT()) * config.agvSpeedMps() * 100 / Math.max(1, move.distanceCm()))));
			agvs.add(m);
		});
		Map<String, Object> m = new LinkedHashMap<>();
		m.put("operationId", run.operationId());
		m.put("runId", run.runId());
		m.put("status", run.status());
		m.put("t", s.lastT);
		m.put("startAt", run.planDate() + "T06:00:00+09:00");
		m.put("speed", run.speed());
		m.put("agvActive", s.carryingAgvs.size());
		m.put("agvCount", config.agvCount());
		m.put("agvs", agvs);
		m.put("createdAt", run.createdAt());
		m.put("lastReportAt", run.lastReportAt());
		int total = vehicles.size();
		m.put("progress", Map.of("completed", s.completedAt.size(), "inProgress", s.inProgress(), "waiting",
				total - s.completedAt.size() - s.inProgress(), "total", total));
		m.put("forecast", Map.of("lastCompleteAt", hm(f.projectedLast), "planLastCompleteAt", hm(f.planLast),
				"overLimitCount", f.overLimit, "overtimeSec", Math.max(0, Math.round(f.projectedLast - SHIFT_SEC))));
		m.put("dueRisk", f.dueRisk);
		m.put("cells", cells);
		m.put("cellCounts", cellCounts(s));
		m.put("cellUtilAvg", round2(util.values().stream().mapToDouble(Double::doubleValue).average().orElse(0)));
		m.put("bottleneckCell", bottleneck);
		return m;
	}

	/** 현재 공장 레이아웃의 모든 셀을 한 번씩 세며, 사건이 없는 셀은 대기로 둔다. */
	private Map<String, Integer> cellCounts(RunEvents.Summary summary) {
		int working = 0, setup = 0, blocked = 0, idle = 0;
		for (Object entry : (List<?>) calcs.layoutFor().get("cells")) {
			String id = RunEvents.cell((String) ((Map<?, ?>) entry).get("cellId"));
			RunEvents.Cell cell = summary.cells.get(id);
			if (cell != null && "BLOCKED".equals(cell.state)) blocked++;
			else if (cell != null && cell.inSetup) setup++;
			else if (cell != null && "WORKING".equals(cell.state)) working++;
			else idle++;
		}
		Map<String, Integer> counts = new LinkedHashMap<>();
		counts.put("working", working);
		counts.put("setup", setup);
		counts.put("blocked", blocked);
		counts.put("idle", idle);
		return counts;
	}

	public List<Map<String, Object>> alerts(int limit, OffsetDateTime now) {
		Run op = activeRun("OPERATION");
		Run today = op != null ? null : todayRecord(now);
		if (today != null) op = today;
		if (op == null) op = lastRun("OPERATION", null);
		if (op == null) return List.of();
		RunEvents.Summary s = today != null ? summaryAt(today, now) : summary(op);
		List<Map<String, Object>> out = new ArrayList<>();
		int n = 0;
		for (RunEvents.Block b : s.blocks) {
			if (b.sec() < 120) continue; // 2분 미만 막힘은 흔해서 알림으로 안 띄운다
			String where = b.cellId() != null ? b.cellId().replace("-0", "") : b.agvId();
			String text = ("cellBlock".equals(b.kind()) ? where + " 블로킹 " : "AGV 정체 " + where + " ")
					+ Math.round(b.sec() / 60) + "분" + (b.vehicleId() != null ? " · " + b.vehicleId() : "");
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("id", "AL-" + (++n));
			m.put("kind", b.kind());
			m.put("at", hm(b.at()));
			m.put("text", text);
			out.add(m);
		}
		Forecast f = forecast(op, today != null ? summary(op) : s);
		Double behindAt = behindSince(op, s);
		if (f.lagSec >= BEHIND_SEC && behindAt != null) {
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("id", "AL-" + (++n));
			m.put("kind", "behindPlan");
			m.put("at", hm(behindAt));
			m.put("text", "계획보다 " + Math.round(f.lagSec / 60) + "분 늦어요 · " + (today != null ? "" : "예상 ") + "마지막 완료 " + hm(f.projectedLast));
			out.add(m);
		}
		out.sort(java.util.Comparator.comparing((Map<String, Object> m) -> (String) m.get("at")).reversed()); // 최근 것이 위로
		return out.subList(0, Math.min(limit, out.size()));
	}

	/** 계획보다 10분 넘게 늦은 상태가 시작된 시각. 지금 늦지 않으면 null. */
	private Double behindSince(Run run, RunEvents.Summary act) {
		List<Double> plan = planSummary(run).completedAt.values().stream().sorted().toList();
		List<Double> actual = act.completedAt.values().stream().sorted().toList();
		if (plan.isEmpty()) return null;
		if (actual.isEmpty()) return act.lastT >= plan.getFirst() + BEHIND_SEC ? plan.getFirst() + BEHIND_SEC : null;
		Double since = null;
		for (int i = 0; i < Math.min(plan.size(), actual.size()); i++) {
			if (actual.get(i) - plan.get(i) < BEHIND_SEC) since = null;
			else if (since == null) since = actual.get(i);
		}
		return since;
	}

	// ── 생산계획 화면 ────────────────────────────────────

	/**
	 * ERP 계획에 배포안의 예상 완료를 붙인다. 예상은 이 배포의 운영 실적, 없으면 같은 안을 끝까지 돌린 미리보기 기록, 그것도 없으면 계산값이다.
	 * 운영을 중지했으면 예상이 없다(계획 시각만 준다).
	 */
	public ProductionPlanService.PlanView planView(LocalDate date) {
		ProductionPlanService.PlanView plan = plans.plan(date);
		Run last = lastRun("OPERATION", date);
		boolean operating = last != null && ACTIVE.contains(last.status());
		Deployment d = latestDeployment(date);
		Map<String, Double> planned = Map.of();
		Map<String, Double> expected = Map.of();
		Map<String, Object> forecast = null;
		if (d != null) {
			planned = RunEvents.summarize(RunEvents.parse(mapper.readTree(jdbc.queryForObject(
					"SELECT plan_events_json FROM deployment WHERE deployment_id = ?", String.class, d.deploymentId())).get("events"))).completedAt;
			Run op = last != null && d.deploymentId().equals(last.deploymentId()) ? last : null;
			Run basis = op != null ? op : completedRecord(d);
			String source = op == null ? (basis == null ? "CALCULATION" : "PREVIEW")
					: operating || "COMPLETED".equals(op.status()) ? "OPERATION" : "STOPPED";
			double planLast = planned.values().stream().mapToDouble(Double::doubleValue).max().orElse(0);
			forecast = new LinkedHashMap<>();
			forecast.put("source", source);
			long planOver = planned.values().stream().filter(t -> t > SHIFT_SEC).count();
			forecast.put("planLastCompleteAt", hm(planLast));
			forecast.put("planOverLimitCount", planOver);
			forecast.put("lastCompleteAt", null);
			forecast.put("overLimitCount", null);
			if ("CALCULATION".equals(source)) {
				expected = planned;
				forecast.put("lastCompleteAt", hm(planLast));
				forecast.put("overLimitCount", planOver);
			} else if (!"STOPPED".equals(source)) {
				RunEvents.Summary act = summary(basis);
				Forecast f = forecast(basis, act);
				expected = new HashMap<>();
				for (var e : planned.entrySet()) expected.put(e.getKey(), act.completedAt.getOrDefault(e.getKey(), e.getValue() + f.lagSec));
				forecast.put("lastCompleteAt", hm(f.projectedLast));
				forecast.put("overLimitCount", f.overLimit);
			}
		}
		List<ProductionPlanService.PlanLine> items = new ArrayList<>();
		for (ProductionPlanService.PlanLine l : plan.items()) {
			String status = "IN_PRODUCTION".equals(l.status()) && !operating ? "STOPPED" : l.status();
			items.add(new ProductionPlanService.PlanLine(l.lineId(), l.planDate(), l.model(), l.options(), l.qty(), l.dueDate(),
					l.dueAt(), status, l.progress(), l.vehicles(), l.needsReplan(), lastOf(l, expected), lastOf(l, planned)));
		}
		return new ProductionPlanService.PlanView(plan.planDate(), plan.revision(), plan.receivedAt(), items, plan.total(), forecast);
	}

	/** 그 줄의 마지막 차가 끝나는 시각. 배포 뒤에 계획이 바뀌어 모르는 차가 있으면 null. */
	private static String lastOf(ProductionPlanService.PlanLine line, Map<String, Double> times) {
		if (!times.keySet().containsAll(line.vehicles())) return null;
		return hm(line.vehicles().stream().mapToDouble(times::get).max().orElse(0));
	}

	/** 생산계획 한 줄과 차마다의 상태(DONE / IN_PROGRESS / STOPPED / WAITING). */
	@SuppressWarnings("unchecked")
	public Map<String, Object> planLine(LocalDate date, String lineId) {
		ProductionPlanService.PlanLine line = planView(date).items().stream().filter(x -> x.lineId().equals(lineId))
				.findFirst().orElseThrow(() -> ApiException.notFound("PLAN_LINE", lineId));
		Run last = lastRun("OPERATION", date);
		// 운영 뒤에 ERP 계획을 다시 받았으면 줄이 처음 상태(PLANNED)라 예전 운영을 보지 않는다
		RunEvents.Summary s = last == null || "PLANNED".equals(line.status()) ? new RunEvents.Summary() : summary(last);
		List<Map<String, Object>> vehicles = new ArrayList<>();
		for (String v : line.vehicles()) {
			String state = s.completedAt.containsKey(v) ? "DONE" : !s.releasedAt.containsKey(v) ? "WAITING"
					: "STOPPED".equals(line.status()) ? "STOPPED" : "IN_PROGRESS";
			vehicles.add(Map.of("vehicleId", v, "state", state));
		}
		Map<String, Object> out = new LinkedHashMap<>(mapper.convertValue(line, Map.class));
		out.put("vehicles", vehicles);
		return out;
	}

	/** 계획 대비 실적: 차마다 계획 완료 vs 실제 완료와 늦어진 원인. 늦은 순. */
	public List<Map<String, Object>> planVsActual(String runId, int limit) {
		Run run = run(runId);
		RunEvents.Summary plan = planSummary(run);
		RunEvents.Summary act = summary(run);
		Map<String, Vehicle> byId = new HashMap<>();
		for (Vehicle v : vehicles(run)) byId.put(v.vehicleId(), v);
		List<Map<String, Object>> out = new ArrayList<>();
		act.completedAt.forEach((vid, actual) -> {
			Double planned = plan.completedAt.get(vid);
			if (planned == null) return;
			double diff = actual - planned;
			List<RunEvents.Cause> causes = new ArrayList<>(act.causesOf(vid));
			// 원인은 실제에서 계획보다 더 기다린 만큼만 센다
			Map<String, Double> planCause = new HashMap<>();
			for (RunEvents.Cause c : plan.causesOf(vid)) planCause.put(c.kind() + "|" + c.cellId(), c.sec());
			List<Map<String, Object>> extra = new ArrayList<>();
			double explained = 0;
			for (RunEvents.Cause c : causes) {
				double more = c.sec() - planCause.getOrDefault(c.kind() + "|" + c.cellId(), 0.0);
				if (more < 60) continue;
				Map<String, Object> cm = new LinkedHashMap<>();
				cm.put("kind", c.kind());
				if (c.cellId() != null) cm.put("cellId", c.cellId());
				cm.put("sec", Math.round(more));
				extra.add(cm);
				explained += more;
			}
			Map<String, Object> m = new LinkedHashMap<>();
			Vehicle v = byId.get(vid);
			m.put("vehicleId", vid);
			m.put("model", v == null ? null : v.model());
			m.put("planCompleteT", Math.round(planned));
			m.put("actualCompleteT", Math.round(actual));
			m.put("diffSec", Math.round(diff));
			m.put("causes", extra);
			m.put("unexplainedSec", Math.round(Math.max(0, diff - explained)));
			out.add(m);
		});
		out.sort((a, b) -> Long.compare((long) b.get("diffSec"), (long) a.get("diffSec")));
		return out.subList(0, Math.min(limit, out.size()));
	}

	/** type = operation(운영) / preview(안별 시뮬레이션). 미리보기는 Unreal이 받아 간 것과 기다리는 것만 준다. */
	public List<Map<String, Object>> statsRuns(LocalDate from, LocalDate to, String type) {
		List<Run> runs = switch (type) {
			case "operation" -> operationRuns(from, to);
			case "preview" -> previewRuns(from, to);
			default -> throw new IllegalArgumentException("type은 operation/preview 중 하나예요");
		};
		List<Map<String, Object>> out = new ArrayList<>();
		for (Run run : runs) {
			RunEvents.Summary s = summary(run);
			Forecast f = forecast(run, s);
			Deployment d = run.deploymentId() == null ? null : deployment(run.deploymentId());
			List<Vehicle> vehicles = vehicles(run);
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("runId", run.runId());
			m.put("type", type);
			m.put("planDate", run.planDate().toString());
			m.put("plan", Map.of("lines", vehicles.stream().map(Vehicle::lineId).distinct().count(), "vehicles", vehicles.size()));
			m.put("status", run.status());
			m.put("speed", run.lastSeq() > 0 ? run.speed() : null); // 첫 실적이 오기 전에는 Unreal의 배속을 모른다
			m.put("completed", s.completedAt.size());
			Map<String, Object> dep = new LinkedHashMap<>();
			dep.put("strategyId", run.strategyId());
			dep.put("label", LABEL.getOrDefault(run.strategyId(), run.strategyId()));
			dep.put("method", d == null ? null : d.method());
			dep.put("deployedBy", d == null ? null : d.deployedBy());
			dep.put("deployedAt", d == null ? null : d.deployedAt());
			m.put("deployment", dep);
			m.put("planLastCompleteAt", hm(f.planLast));
			boolean done = "COMPLETED".equals(run.status());
			m.put("actualLastCompleteAt", done ? hm(lastDone(s)) : null);
			long over = done ? s.completedAt.values().stream().filter(t -> t > SHIFT_SEC).count() : f.overLimit;
			m.put("planOverLimitCount", planSummary(run).completedAt.values().stream().filter(t -> t > SHIFT_SEC).count());
			m.put("overLimitCount", over);
			m.put("overtimeSec", done ? Math.max(0, Math.round(lastDone(s) - SHIFT_SEC)) : 0);
			// 같은 계산기로 낸 예상과 실제. 끝까지 안 돈 실행은 하루 전체와 견줄 수 없어 실제를 비운다
			Map<String, Object> kpi = new LinkedHashMap<>();
			kpi.put("expected", read(run.expectedKpiJson()));
			kpi.put("executed", done && run.executedKpiJson() != null ? read(run.executedKpiJson()) : null);
			m.put("kpi", kpi);
			m.put("requiredOrderIds", read(run.requiredJson()));
			m.put("approvedLateCount", d == null ? null : d.approvedLateCount());
			out.add(m);
		}
		return out;
	}

	public List<Map<String, Object>> estimateAccuracy(LocalDate from, LocalDate to) {
		List<Map<String, Object>> out = new ArrayList<>();
		for (Run run : operationRuns(from, to)) {
			if (!"COMPLETED".equals(run.status()) && !"STOPPED".equals(run.status())) continue;
			RunEvents.Summary act = summary(run);
			RunEvents.Summary plan = planSummary(run);
			boolean done = "COMPLETED".equals(run.status());
			double sum = 0;
			int n = 0;
			for (var e : act.completedAt.entrySet()) {
				Double p = plan.completedAt.get(e.getKey());
				if (p != null) { sum += e.getValue() - p; n++; }
			}
			Map<String, Object> m = new LinkedHashMap<>();
			m.put("runId", run.runId());
			m.put("planDate", run.planDate().toString());
			m.put("status", run.status());
			m.put("completeDiffMin", done ? Math.round((lastDone(act) - lastDone(plan)) / 60) : null);
			m.put("lateCountDiff", lateCount(run, act) - lateCount(run, plan));
			m.put("vehicleCompleteDiffAvgMin", n == 0 ? null : Math.round(sum / n / 60));
			out.add(m);
		}
		return out;
	}

	/** runId가 있으면 그 실행, 없으면 기간 안의 가장 최근 운영. 하루에 운영이 여러 번일 수 있다. */
	private Run statsRun(LocalDate from, LocalDate to, String runId) {
		return runId != null ? run(runId) : operationRuns(from, to).stream().findFirst().orElse(null);
	}

	public Map<String, Object> cellUtil(LocalDate from, LocalDate to, String runId) {
		Run run = statsRun(from, to, runId);
		if (run == null) return Map.of("cells", List.of());
		Map<String, Double> plan = planSummary(run).cellUtil();
		Map<String, Double> act = summary(run).cellUtil();
		List<Map<String, Object>> cells = new ArrayList<>();
		plan.forEach((id, u) -> cells.add(Map.of("cellId", id, "planUtil", round2(u), "actualUtil", round2(act.getOrDefault(id, 0.0)))));
		return Map.of("cells", cells);
	}

	public List<Map<String, Object>> leadTime(LocalDate from, LocalDate to, String runId) {
		Run run = statsRun(from, to, runId);
		if (run == null) return List.of();
		RunEvents.Summary plan = planSummary(run);
		RunEvents.Summary act = summary(run);
		Map<String, double[]> byModel = new java.util.TreeMap<>(); // model → [대수, 계획 합, 실제 합]
		for (Vehicle v : vehicles(run)) {
			Double a = act.completedAt.get(v.vehicleId()), ar = act.releasedAt.get(v.vehicleId());
			Double p = plan.completedAt.get(v.vehicleId()), pr = plan.releasedAt.get(v.vehicleId());
			if (a == null || ar == null || p == null || pr == null) continue;
			double[] x = byModel.computeIfAbsent(v.model(), k -> new double[3]);
			x[0]++;
			x[1] += p - pr;
			x[2] += a - ar;
		}
		List<Map<String, Object>> out = new ArrayList<>();
		byModel.forEach((model, x) -> out.add(Map.of("model", model, "count", (int) x[0],
				"planMin", Math.round(x[1] / x[0] / 60), "actualMin", Math.round(x[2] / x[0] / 60))));
		return out;
	}

	/** 미리보기 상단 표시: 계산 예상 완료와 실제 페이스로 본 완료. */
	private Map<String, Object> previewLive(Run run) {
		RunEvents.Summary s = summary(run);
		Forecast f = forecast(run, s);
		double agvWait = 0;
		for (RunEvents.Block b : s.blocks) if ("agvBlock".equals(b.kind())) agvWait += b.sec();
		Map<String, Object> m = new LinkedHashMap<>();
		m.put("t", s.lastT);
		m.put("estLastCompleteAt", hm(f.planLast));
		m.put("projectedLastCompleteAt", hm(f.projectedLast));
		m.put("agvWaitSec", Math.round(agvWait));
		m.put("inProgress", s.inProgress());
		m.put("cellCounts", cellCounts(s));
		return m;
	}

	// ── 계획 대비 진행 추정 ──────────────────────────────

	record Forecast(double planLast, double projectedLast, double lagSec, int overLimit, List<Map<String, Object>> dueRisk) {}

	/**
	 * shortcut: 지금까지 k대가 나왔으면 계획의 k번째 완료 시각과 비교한 지연(lag)을 남은 차 전체에 그대로 더한다.
	 * 셀별 병목이 풀리거나 심해지는 건 반영 못 한다. 정확히 하려면 남은 차를 계산기로 다시 돌린다.
	 */
	private Forecast forecast(Run run, RunEvents.Summary act) {
		RunEvents.Summary plan = planSummary(run);
		List<Double> planTimes = new ArrayList<>(plan.completedAt.values());
		planTimes.sort(Double::compare);
		double planLast = planTimes.isEmpty() ? 0 : planTimes.getLast();
		int k = act.completedAt.size();
		double lag = 0;
		if (k > 0 && k <= planTimes.size()) {
			double actK = act.completedAt.values().stream().mapToDouble(Double::doubleValue).max().orElse(0);
			lag = actK - planTimes.get(k - 1);
		} else if (k == 0 && act.lastT > 0 && !planTimes.isEmpty() && act.lastT > planTimes.getFirst()) {
			lag = act.lastT - planTimes.getFirst(); // 아직 한 대도 안 나왔는데 계획 첫 완료 시각이 지났다
		}
		lag = Math.max(0, lag);
		// 끝난 기록을 중간 시각까지만 볼 때는 아직 안 끝난 것으로 계산한다
		boolean done = "COMPLETED".equals(run.status()) && (act.lastT >= run.lastT() || act.completedAt.size() >= plan.completedAt.size());
		double projected = done ? lastDone(act) : Math.max(act.lastT, planLast + lag);
		int over = 0;
		List<Map<String, Object>> risk = new ArrayList<>();
		Map<String, Long> dueSec = new HashMap<>();
		for (Vehicle v : vehicles(run)) {
			OffsetDateTime due = OffsetDateTime.parse(v.dueAt());
			dueSec.put(v.vehicleId(), java.time.Duration.between(run.planDate().atTime(6, 0).atOffset(KST), due).getSeconds());
		}
		for (var e : plan.completedAt.entrySet()) {
			Double actual = act.completedAt.get(e.getKey());
			double expected = actual != null ? actual : e.getValue() + lag;
			if (expected > SHIFT_SEC) over++;
			Long due = dueSec.get(e.getKey());
			if (actual == null && due != null && expected > due - 1800) { // 납기 30분 전보다 늦을 것 같은 차
				Map<String, Object> m = new LinkedHashMap<>();
				m.put("vehicleId", e.getKey());
				m.put("dueAt", run.planDate().atTime(6, 0).atOffset(KST).plusSeconds(due).toString());
				m.put("expectedLateSec", Math.max(0, Math.round(expected - due)));
				m.put("behindPlanSec", Math.round(lag));
				risk.add(m);
			}
		}
		risk.sort((a, b) -> Long.compare((long) b.get("expectedLateSec"), (long) a.get("expectedLateSec")));
		return new Forecast(planLast, projected, lag, over, risk.subList(0, Math.min(5, risk.size())));
	}

	/** 마지막 차가 출고된 시각(AGV 복귀 같은 뒤 사건은 빼고). */
	private static double lastDone(RunEvents.Summary s) {
		return s.completedAt.values().stream().mapToDouble(Double::doubleValue).max().orElse(0);
	}

	private int lateCount(Run run, RunEvents.Summary s) {
		int late = 0;
		for (Vehicle v : vehicles(run)) {
			Double t = s.completedAt.get(v.vehicleId());
			long due = java.time.Duration.between(run.planDate().atTime(6, 0).atOffset(KST), OffsetDateTime.parse(v.dueAt())).getSeconds();
			if (t != null && t > due) late++;
		}
		return late;
	}

	// ── 읽기 도우미 ──────────────────────────────────────

	private List<RunEvents.Ev> events(Run run) {
		List<RunEvents.Ev> events = new ArrayList<>();
		for (String batch : jdbc.queryForList("SELECT events_json FROM run_batch WHERE run_id = ? ORDER BY seq", String.class, run.runId())) {
			events.addAll(RunEvents.parse(mapper.readTree(batch)));
		}
		events.sort((a, b) -> Double.compare(a.t(), b.t()));
		return events;
	}

	RunEvents.Summary summary(Run run) {
		RunEvents.Summary s = RunEvents.summarize(events(run));
		s.lastT = Math.max(s.lastT, run.lastT());
		return s;
	}

	private RunEvents.Summary planSummary(Run run) {
		return RunEvents.summarize(RunEvents.parse(mapper.readTree(run.planEventsJson()).get("events")));
	}

	private List<Vehicle> vehicles(Run run) {
		return List.of(mapper.readValue(run.vehiclesJson(), Vehicle[].class));
	}

	Run run(String runId) {
		List<Run> rows = jdbc.query("SELECT * FROM sim_run WHERE run_id = ?", this::runRow, runId);
		if (rows.isEmpty()) throw ApiException.notFound("RUN", runId);
		return rows.getFirst();
	}

	private Run runByOperation(String operationId) {
		List<Run> rows = jdbc.query("SELECT * FROM sim_run WHERE operation_id = ?", this::runRow, operationId);
		if (rows.isEmpty()) throw ApiException.notFound("OPERATION", operationId);
		return rows.getFirst();
	}

	private Run activeRun(String kind) {
		List<Run> rows = jdbc.query("SELECT * FROM sim_run WHERE kind = ? AND status IN ('READY','RUNNING','PAUSED') "
				+ "ORDER BY created_at DESC", this::runRow, kind);
		return rows.isEmpty() ? null : rows.getFirst();
	}

	private Run lastRun(String kind, LocalDate date) {
		List<Run> rows = jdbc.query("SELECT * FROM sim_run WHERE kind = ? ORDER BY created_at DESC", this::runRow, kind);
		return rows.stream().filter(r -> date == null || r.planDate().equals(date)).findFirst().orElse(null);
	}

	private List<Run> operationRuns(LocalDate from, LocalDate to) {
		return jdbc.query("SELECT * FROM sim_run WHERE kind = 'OPERATION' AND plan_date BETWEEN ? AND ? "
				+ "ORDER BY plan_date DESC, created_at DESC", this::runRow, Date.valueOf(from), Date.valueOf(to));
	}

	private List<Run> previewRuns(LocalDate from, LocalDate to) {
		return jdbc.query("SELECT * FROM sim_run WHERE kind = 'PREVIEW' AND plan_date BETWEEN ? AND ? "
				+ "AND (started_at IS NOT NULL OR status = 'READY') ORDER BY created_at DESC", this::runRow, Date.valueOf(from), Date.valueOf(to));
	}

	private Deployment latestDeploymentAny() {
		List<Deployment> rows = jdbc.query("SELECT * FROM deployment ORDER BY deployed_at DESC", this::deploymentRow);
		return rows.isEmpty() ? null : rows.getFirst();
	}

	/** DP-20261215-001 꼴. 생산일마다 1부터. */
	private String nextId(String prefix, String table, String column, LocalDate date) {
		String head = prefix + "-" + date.format(DateTimeFormatter.BASIC_ISO_DATE) + "-";
		Integer n = jdbc.queryForObject("SELECT MAX(CAST(SUBSTRING(" + column + " FROM " + (head.length() + 1) + ") AS INTEGER)) FROM " + table + " WHERE " + column + " LIKE ?", Integer.class, head + "%");
		return head + "%03d".formatted((n == null ? 0 : n) + 1);
	}

	private Run runRow(ResultSet rs, int i) throws SQLException {
		return new Run(rs.getString("run_id"), rs.getString("kind"), rs.getString("operation_id"), rs.getString("deployment_id"),
				rs.getString("calc_id"), rs.getObject("plan_date", LocalDate.class), rs.getString("strategy_id"),
				rs.getString("rule_set_version"), rs.getString("params_json"), rs.getString("required_order_ids_json"),
				rs.getString("expected_kpi_json"), rs.getString("executed_kpi_json"), rs.getString("plan_events_json"), rs.getString("vehicles_json"),
				rs.getString("status"), rs.getString("stop_reason"), KstTime.read(rs, "created_at"),
				KstTime.read(rs, "started_at"), KstTime.read(rs, "ended_at"),
				rs.getDouble("speed"), rs.getDouble("last_t"), rs.getInt("last_seq"),
				KstTime.read(rs, "last_report_at"));
	}

	@SuppressWarnings("unchecked")
	private Deployment deploymentRow(ResultSet rs, int i) throws SQLException {
		String strategy = rs.getString("strategy_id");
		return new Deployment(rs.getString("deployment_id"), rs.getString("calc_id"), strategy,
				LABEL.getOrDefault(strategy, strategy), rs.getString("rule_set_version"),
				(Map<String, Object>) read(rs.getString("params_json")), (List<String>) read(rs.getString("required_order_ids_json")),
				rs.getObject("plan_date", LocalDate.class), KstTime.read(rs, "deployed_at"),
				rs.getString("deployed_by"), rs.getString("method"), rs.getObject("approved_late_count", Integer.class));
	}

	private String json(Object value) {
		return mapper.writeValueAsString(value);
	}

	private Object read(String json) {
		return mapper.readValue(json, Object.class);
	}

	/** 시뮬 초(06:00부터) → "HH:mm". 자정을 넘으면 24:10처럼 이어서 센다. */
	static String hm(double sec) {
		long min = 6 * 60 + (long) Math.ceil(sec / 60);
		return "%02d:%02d".formatted(min / 60, min % 60);
	}

	private static double round2(double v) {
		return Math.round(v * 100) / 100.0;
	}
}
