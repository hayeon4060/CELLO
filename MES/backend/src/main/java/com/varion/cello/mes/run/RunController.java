package com.varion.cello.mes.run;

import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.util.List;
import java.util.Map;
import java.util.stream.Stream;

import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestHeader;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

import com.varion.cello.mes.dashboard.DashboardAlerts;
import com.varion.cello.mes.master.MasterCatalog;

/** 배포·운영·미리보기(웹), 실행 지시·실적(Unreal), 대시보드·통계(웹). 모양은 docs/05 §2.6~2.11. */
@RestController
@RequestMapping("/api")
public class RunController {

	private final RunService runs;
	private final MasterCatalog master;
	private final DashboardAlerts erpAlerts;
	private volatile Long unrealSeenAt; // Unreal 쪽 요청을 마지막으로 받은 때(System.nanoTime). 재시작하면 다시 센다

	public RunController(RunService runs, MasterCatalog master, DashboardAlerts erpAlerts) {
		this.runs = runs;
		this.master = master;
		this.erpAlerts = erpAlerts;
	}

	// 웹: 배포·운영·미리보기

	@PostMapping("/production-plans/{planDate}/deployments")
	public RunService.Deployment deploy(@PathVariable LocalDate planDate, @RequestBody RunService.DeployRequest body,
			@RequestHeader(value = "X-User", required = false) String user) {
		return runs.deploy(planDate, body, actor(user));
	}

	@GetMapping("/deployments")
	public List<RunService.Deployment> deployments(@RequestParam LocalDate planDate) {
		return runs.deployments(planDate);
	}

	@PostMapping("/previews")
	public Map<String, Object> preview(@RequestBody RunService.PreviewRequest body) {
		return runs.startPreview(body);
	}

	public record OperationRequest(String deploymentId) {}

	@PostMapping("/operations")
	public Map<String, Object> startOperation(@RequestBody OperationRequest body) {
		return runs.startOperation(body == null ? null : body.deploymentId());
	}

	@GetMapping("/operations/current")
	public Map<String, Object> current() {
		Map<String, Object> out = runs.current();
		Long seen = unrealSeenAt;
		out.put("unrealSilentSec", seen == null ? null : (System.nanoTime() - seen) / 1_000_000_000L);
		return out;
	}

	@GetMapping("/operations/{operationId}/stop-preview")
	public Map<String, Object> stopPreview(@PathVariable String operationId) {
		return runs.stopPreview(operationId);
	}

	@PostMapping("/operations/{operationId}/stop")
	public Map<String, Object> stop(@PathVariable String operationId) {
		return runs.stopOperation(operationId);
	}

	// 웹: 대시보드·통계

	@GetMapping("/dashboard/summary")
	public Map<String, Object> summary() {
		return runs.dashboard(master.operation(), OffsetDateTime.now(RunService.KST));
	}

	@GetMapping("/dashboard/alerts")
	public List<Object> alerts(@RequestParam(defaultValue = "20") int limit) {
		int max = Math.max(1, Math.min(limit, 100));
		// 운영 알림이 먼저, 00시 ERP 자동 수신 알림이 뒤
		return Stream.concat(runs.alerts(max, OffsetDateTime.now(RunService.KST)).stream(), erpAlerts.recent(max).stream()).limit(max).toList();
	}

	@GetMapping("/runs/{runId}/plan-vs-actual")
	public List<Map<String, Object>> planVsActual(@PathVariable String runId, @RequestParam(defaultValue = "20") int limit) {
		return runs.planVsActual(runId, Math.max(1, Math.min(limit, 500)));
	}

	@GetMapping("/stats/runs")
	public List<Map<String, Object>> statsRuns(@RequestParam LocalDate from, @RequestParam LocalDate to,
			@RequestParam(defaultValue = "operation") String type) {
		return runs.statsRuns(from, to, type);
	}

	@GetMapping("/stats/estimate-accuracy")
	public List<Map<String, Object>> accuracy(@RequestParam LocalDate from, @RequestParam LocalDate to) {
		return runs.estimateAccuracy(from, to);
	}

	@GetMapping("/stats/cell-util")
	public Map<String, Object> cellUtil(@RequestParam LocalDate from, @RequestParam LocalDate to) {
		return runs.cellUtil(from, to);
	}

	@GetMapping("/stats/lead-time")
	public List<Map<String, Object>> leadTime(@RequestParam LocalDate from, @RequestParam LocalDate to) {
		return runs.leadTime(from, to);
	}

	// Unreal: 지시 받기·실적 보내기 (docs/06 §4~5)

	/** 지금 돌릴 실행(운영 우선, 없으면 미리보기). 없으면 204. Unreal이 몇 초마다 물어본다. */
	@GetMapping("/runs/active")
	public ResponseEntity<Map<String, Object>> active() {
		unrealSeenAt = System.nanoTime();
		Map<String, Object> run = runs.active();
		return run == null ? ResponseEntity.noContent().build() : ResponseEntity.ok(run);
	}

	@GetMapping("/runs/{runId}/work-orders")
	public Map<String, Object> workOrders(@PathVariable String runId) {
		unrealSeenAt = System.nanoTime();
		return runs.workOrders(runId);
	}

	@GetMapping("/runs/{runId}/layout")
	public Map<String, Object> layout(@PathVariable String runId) {
		unrealSeenAt = System.nanoTime();
		return runs.layout(runId);
	}

	/** 계산기가 예상한 사건(docs/06 §5 형식). 실적과 비교하거나, Unreal 없이 시험할 때(scripts/fake-unreal.mjs) 쓴다. */
	@GetMapping("/runs/{runId}/plan-events")
	public Object planEvents(@PathVariable String runId) {
		return runs.planEvents(runId);
	}

	@PostMapping("/runs/{runId}/start")
	public Map<String, Object> start(@PathVariable String runId) {
		unrealSeenAt = System.nanoTime();
		return runs.started(runId);
	}

	@PostMapping("/runs/{runId}/actuals")
	public Map<String, Object> actuals(@PathVariable String runId, @RequestBody RunService.ActualsBatch body) {
		unrealSeenAt = System.nanoTime();
		return runs.actuals(runId, body);
	}

	@GetMapping("/runs/{runId}/actuals")
	public List<Map<String, Object>> storedActuals(@PathVariable String runId) {
		return runs.storedActuals(runId);
	}

	@PostMapping("/runs/{runId}/complete")
	public Map<String, Object> complete(@PathVariable String runId, @RequestBody(required = false) RunService.CompleteRequest body) {
		unrealSeenAt = System.nanoTime();
		return runs.complete(runId, body);
	}

	/** 프론트는 X-User를 encodeURIComponent로 보낸다(한글 이름). 없으면 "알 수 없음". */
	private static String actor(String header) {
		if (header == null || header.isBlank()) return "알 수 없음";
		String name = URLDecoder.decode(header, StandardCharsets.UTF_8).strip();
		return name.length() > 100 ? name.substring(0, 100) : name;
	}
}
