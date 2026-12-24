package com.varion.cello.mes.run;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;
import static org.mockito.ArgumentMatchers.argThat;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.atLeastOnce;
import static org.mockito.Mockito.verify;

import java.time.OffsetDateTime;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.locks.LockSupport;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.messaging.simp.SimpMessagingTemplate;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.test.context.bean.override.mockito.MockitoSpyBean;
import org.springframework.transaction.support.TransactionTemplate;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

import com.varion.cello.mes.calculation.CalculationService;
import com.varion.cello.mes.master.MasterCatalog;

import tools.jackson.databind.JsonNode;
import tools.jackson.databind.ObjectMapper;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class RunApiTests {
	@LocalServerPort int port;
	@Autowired CalculationService calcs;
	@Autowired ObjectMapper mapper;
	@Autowired RunService runs;
	@Autowired MasterCatalog master;
	@Autowired JdbcTemplate jdbc;
	@Autowired TransactionTemplate tx;
	@MockitoSpyBean SimpMessagingTemplate messaging;

	/** 배포 → 운영 시작 → Unreal이 계산과 똑같이 실행해 보고 → 대시보드·통계가 계획과 같게 나온다. */
	@Test
	void operationFlowFromDeployToStats() {
		RestClient api = RestClient.create("http://localhost:" + port);
		api.post().uri("/api/production-plans/import").body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
		var required = List.of("SO-24121501");
		Map<?, ?> calc = api.post().uri("/api/production-plans/2026-12-15/calculations")
				.body(Map.of("strategies", List.of(Map.of("strategyId", "FIFO"), Map.of("strategyId", "MAKESPAN"),
								Map.of("strategyId", "SLACK", "params", Map.of("priority", 1))),
						"requiredOrderIds", required)).retrieve().body(Map.class);
		String calcId = (String) calc.get("calcId");
		int vehicles = (int) ((Map<?, ?>) calc.get("basis")).get("vehicles");

		Map<?, ?> preview = api.post().uri("/api/previews")
				.body(Map.of("calcId", calcId, "strategyId", "SLACK")).retrieve().body(Map.class);
		Map<?, ?> previewActive = api.get().uri("/api/runs/active").retrieve().body(Map.class);
		Map<?, ?> previewStrategy = (Map<?, ?>) previewActive.get("strategy");
		assertThat(previewStrategy.get("params")).isEqualTo(Map.of("priority", 1.0));
		assertThat(previewStrategy.get("requiredOrderIds")).isEqualTo(required);
		assertThat(((Map<?, ?>) preview.get("live")).get("cellCounts"))
				.isEqualTo(Map.of("working", 0, "setup", 0, "blocked", 0, "idle", 12));
		assertThat(api.get().uri("/api/runs/active").retrieve().body(Map.class).get("runId"))
				.isEqualTo(preview.get("runId"));
		verifyActiveNotice(preview.get("runId"), "PREVIEW", "READY");

		assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/deployments")
				.body(Map.of("calcId", calcId, "strategyId", "NOPE")).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		Map<?, ?> dep = api.post().uri("/api/production-plans/2026-12-15/deployments").header("X-User", "%EA%B9%80%EA%B4%80%EB%A6%AC")
				.body(Map.of("calcId", calcId, "strategyId", "SLACK", "ruleSetVersion", "0.5.0-draft",
						"params", previewStrategy.get("params"), "requiredOrderIds", required))
				.retrieve().body(Map.class);
		assertThat(dep.get("deploymentId")).isEqualTo("DP-20261215-001");
		assertThat(dep.get("deployedBy")).isEqualTo("김관리");
		// 생산계획: 배포하면 예상 완료가 나오고, 돌려 본 기록이 없으면 계산값이다
		assertThat(forecast(api).get("source")).isEqualTo("CALCULATION");
		assertThat(forecast(api).get("lastCompleteAt")).isEqualTo(forecast(api).get("planLastCompleteAt"));
		assertThat(forecast(api).get("planOverLimitCount")).isNotNull().isEqualTo(forecast(api).get("overLimitCount"));
		assertThat(lines(api)).allSatisfy(l -> {
			assertThat(l.get("planCompleteAt")).isNotNull();
			assertThat(l.get("forecastCompleteAt")).isEqualTo(l.get("planCompleteAt"));
		});
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("reason")).isEqualTo("READY");

		Map<?, ?> op = api.post().uri("/api/operations").body(Map.of("deploymentId", dep.get("deploymentId"))).retrieve().body(Map.class);
		String runId = (String) op.get("runId");
		verifyActiveNotice(runId, "OPERATION", "READY");
		Map<?, ?> dashboard = api.get().uri("/api/dashboard/summary").retrieve().body(Map.class);
		Map<?, ?> operationLive = (Map<?, ?>) dashboard.get("operation");
		assertThat(operationLive.get("cellCounts"))
				.isEqualTo(Map.of("working", 0, "setup", 0, "blocked", 0, "idle", 12));
		assertThat(dashboard.get("today")).isNull(); // 이 테스트의 생산일은 실제 오늘이 아니다
		assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/deployments")
				.body(Map.of("calcId", calcId, "strategyId", "FIFO")).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.Conflict.class);

		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("unrealSilentSec")).isNull();
		Map<?, ?> active = api.get().uri("/api/runs/active").retrieve().body(Map.class);
		assertThat(active.get("runId")).isEqualTo(runId);
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("unrealSilentSec")).isNull();
		assertThat(((Map<?, ?>) active.get("strategy")).get("strategyId")).isEqualTo("SLACK");
		assertThat(active.get("strategy")).isEqualTo(previewStrategy);
		List<?> orders = (List<?>) api.get().uri("/api/runs/" + runId + "/work-orders").retrieve().body(Map.class).get("vehicles");
		assertThat(orders).hasSize(vehicles);
		assertThat(orders).anySatisfy(order -> assertThat(((Map<?, ?>) order).get("orderId")).isEqualTo(required.getFirst()));
		assertThat(((Map<?, ?>) orders.get(0)).get("dueAt")).isEqualTo("2026-12-15T22:00:00+09:00");

		// Unreal 흉내: 계산기의 예상 사건을 두 묶음으로 보낸다. 두 번째 묶음을 먼저 보내면 1이 빠졌다고 알려 준다.
		JsonNode events = mapper.readTree(calcs.plannedEvents(calcId, "SLACK")).get("events");
		List<JsonNode> all = new ArrayList<>();
		events.forEach(all::add);
		int half = all.size() / 2;
		api.post().uri("/api/runs/" + runId + "/start").retrieve().toBodilessEntity();
		Map<?, ?> second = api.post().uri("/api/runs/" + runId + "/actuals")
				.body(Map.of("seq", 2, "events", all.subList(half, all.size()), "speed", 10)).retrieve().body(Map.class);
		assertThat(second.get("missing")).isEqualTo(List.of(1));
		Map<?, ?> complete = api.post().uri("/api/runs/" + runId + "/complete").body(Map.of("status", "completed", "lastSeq", 2)).retrieve().body(Map.class);
		assertThat(complete.get("result")).isEqualTo("GAP");
		api.post().uri("/api/runs/" + runId + "/actuals").body(Map.of("seq", 1, "events", all.subList(0, half))).retrieve().body(Map.class);
		assertThat(api.post().uri("/api/runs/" + runId + "/actuals").body(Map.of("seq", 1, "events", List.of()))
				.retrieve().body(Map.class).get("result")).isEqualTo("DUPLICATE");

		// 계산과 똑같이 실행했으니 실행 KPI가 예상 KPI와 같다(계산에 걸린 시간만 빼고)
		Map<String, Object> saved = jdbc.queryForMap("SELECT * FROM sim_run WHERE run_id = ?", runId);
		assertThat(saved.get("calculated_at")).isNotNull();
		assertThat(saved.get("input_hash")).isEqualTo(calc.get("inputHash"));
		Map<String, Object> expected = mapper.readValue((String) saved.get("expected_kpi_json"), Map.class);
		Map<String, Object> executed = mapper.readValue((String) saved.get("executed_kpi_json"), Map.class);
		assertThat(executed.keySet()).isEqualTo(expected.keySet());
		expected.remove("computeMillis");
		executed.remove("computeMillis");
		assertThat(executed).isEqualTo(expected);

		// 다 나와서 자동 완료
		assertThat(forecast(api).get("source")).isEqualTo("OPERATION");
		assertThat(lines(api)).allSatisfy(l -> assertThat(l.get("status")).isEqualTo("DONE"));
		assertThat(states(api, lines(api).get(0))).containsOnly("DONE");
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("operation")).isNull();
		verifyActiveNotice(runId, "OPERATION", "COMPLETED");
		List<?> pva = api.get().uri("/api/runs/" + runId + "/plan-vs-actual?limit=10").retrieve().body(List.class);
		assertThat(pva).hasSize(Math.min(10, vehicles));
		assertThat(((Map<?, ?>) pva.get(0)).get("diffSec")).isEqualTo(0);
		List<?> stats = api.get().uri("/api/stats/runs?from=2026-12-01&to=2026-12-31").retrieve().body(List.class);
		Map<?, ?> run = (Map<?, ?>) stats.get(0);
		assertThat(run.get("status")).isEqualTo("COMPLETED");
		assertThat(((Number) run.get("speed")).doubleValue()).isEqualTo(10);
		assertThat(run.get("actualLastCompleteAt")).isEqualTo(run.get("planLastCompleteAt"));
		assertThat(run.get("planOverLimitCount")).isEqualTo(run.get("overLimitCount"));
		Map<?, ?> kpi = (Map<?, ?>) run.get("kpi");
		assertThat(((Map<?, ?>) kpi.get("executed")).get("setupCount")).isNotNull().isEqualTo(((Map<?, ?>) kpi.get("expected")).get("setupCount"));
		Map<?, ?> acc = (Map<?, ?>) api.get().uri("/api/stats/estimate-accuracy?from=2026-12-01&to=2026-12-31").retrieve().body(List.class).get(0);
		assertThat(acc.get("completeDiffMin")).isEqualTo(0);
		List<?> cells = (List<?>) api.get().uri("/api/stats/cell-util?from=2026-12-15&to=2026-12-15").retrieve().body(Map.class).get("cells");
		assertThat(cells).isNotEmpty();
		assertThat(((Map<?, ?>) cells.get(0)).get("cellId").toString()).matches("[A-Z]{2}-\\d\\d");
		assertThat(api.get().uri("/api/stats/lead-time?from=2026-12-15&to=2026-12-15").retrieve().body(List.class)).isNotEmpty();
		// 생산일이 지난 뒤에 끝나도 대시보드가 비지 않고 마지막 결과를 준다
		Map<?, ?> after = api.get().uri("/api/dashboard/summary").retrieve().body(Map.class);
		assertThat(((Map<?, ?>) after.get("operationState")).get("reason")).isEqualTo("LAST_COMPLETED");
		assertThat(((Map<?, ?>) after.get("last")).get("runId")).isEqualTo(runId);
		assertThat(((Map<?, ?>) after.get("last")).get("completed")).isEqualTo(vehicles);
		assertThat(((Map<?, ?>) after.get("last")).get("lastCompleteAt")).isEqualTo(run.get("actualLastCompleteAt"));

		// 안별 시뮬레이션(미리보기)은 따로 조회되고 운영 목록과 섞이지 않는다. 안 켜 보고 바뀐 미리보기는 목록에서 뺀다
		Map<String, Object> pick = Map.of("calcId", calcId, "strategyId", "MAKESPAN");
		api.post().uri("/api/previews").body(pick).retrieve().toBodilessEntity();
		Object laterPreview = api.post().uri("/api/previews").body(pick).retrieve().body(Map.class).get("runId");
		List<?> previews = api.get().uri("/api/stats/runs?from=2026-12-15&to=2026-12-15&type=preview").retrieve().body(List.class);
		assertThat(previews).hasSize(1);
		assertThat(((Map<?, ?>) previews.get(0)).get("runId")).isEqualTo(laterPreview);
		assertThat(((Map<?, ?>) previews.get(0)).get("speed")).isNull(); // 아직 실적이 없다
		List<?> operations = api.get().uri("/api/stats/runs?from=2026-12-15&to=2026-12-15").retrieve().body(List.class);
		assertThat(operations).hasSize(1);
		assertThat(((Map<?, ?>) ((Map<?, ?>) previews.get(0)).get("kpi")).get("executed")).isNull(); // 끝나기 전
		assertThat(((Map<?, ?>) operations.get(0)).get("runId")).isEqualTo(runId);

		// 대시보드 "오늘": 끝난 운영 기록을 08:30까지만 본다. 시험 실행을 새로 열어도 그대로다
		Map<?, ?> mid = today("2026-12-15T08:30:00+09:00");
		assertThat(mid.get("runId")).isEqualTo(runId);
		assertThat(((Map<?, ?>) mid.get("cellCounts")).values().stream().mapToInt(v -> ((Number) v).intValue()).sum()).isEqualTo(12);
		assertThat(mid.get("t")).isEqualTo(2.5 * 3600);
		long done = all.stream().filter(e -> e.get("kind").asString().equals("vehicle.completed") && e.get("t").asDouble() <= 2.5 * 3600).count();
		assertThat(done).isBetween(1L, vehicles - 1L);
		assertThat(((Map<?, ?>) mid.get("progress")).get("completed")).isEqualTo((int) done);
		assertThat(((Map<?, ?>) mid.get("forecast")).get("lastCompleteAt")).isEqualTo(run.get("planLastCompleteAt"));
		assertThat((List<?>) mid.get("agvs")).allSatisfy(a -> assertThat((double) ((Map<?, ?>) a).get("progress")).isBetween(0.0, 1.0));
		// 공장의 하루는 06:00부터: 자정을 넘겨도 전날 계획이고, 다음 날 06:00에 바뀐다
		assertThat(((Map<?, ?>) today("2026-12-16T05:59:00+09:00").get("progress")).get("completed")).isEqualTo(vehicles);
		assertThat(today("2026-12-16T06:00:00+09:00")).isNull();

		// 같은 배포로 운영을 다시 끝까지 돌리면 대시보드는 나중 기록을 보여 준다
		Map<?, ?> again = api.post().uri("/api/operations").body(Map.of("deploymentId", dep.get("deploymentId"))).retrieve().body(Map.class);
		api.post().uri("/api/runs/" + again.get("runId") + "/actuals").body(Map.of("seq", 1, "events", all)).retrieve().toBodilessEntity();
		assertThat(today("2026-12-15T08:30:00+09:00").get("runId")).isEqualTo(again.get("runId"));
		runId = (String) again.get("runId");

		// 중간에 중지해도 그때까지의 실행 KPI가 남는다(finished=false)
		String stopped = runThenStop(api, dep.get("deploymentId"), all.subList(0, half), false);
		Map<String, Object> row = jdbc.queryForMap("SELECT * FROM sim_run WHERE run_id = ?", stopped);
		assertThat(row.get("status")).isEqualTo("STOPPED");
		assertThat(row.get("stop_reason")).isEqualTo("USER");
		Map<String, Object> partial = mapper.readValue((String) row.get("executed_kpi_json"), Map.class);
		assertThat(partial.get("finished")).isEqualTo(false);
		assertThat(partial.get("vehicles")).isEqualTo(vehicles);
		// 중지한 운영은 생산계획에 "생산 중"으로 남지 않고 예상 완료도 없다
		assertThat(forecast(api).get("source")).isEqualTo("STOPPED");
		assertThat(forecast(api).get("planOverLimitCount")).isNotNull();
		assertThat(forecast(api).get("lastCompleteAt")).isNull();
		assertThat(lines(api)).noneSatisfy(l -> assertThat(l.get("status")).isEqualTo("IN_PRODUCTION"));
		assertThat(lines(api)).anySatisfy(l -> {
			assertThat(l.get("status")).isEqualTo("STOPPED");
			assertThat(states(api, l)).contains("STOPPED").doesNotContain("IN_PROGRESS");
		});
		// 하루에 운영이 여러 번이면 고른 실행의 값을 준다
		assertThat(util(api, runId)).isNotEqualTo(util(api, stopped));

		// 실적이 없으면 실행 KPI가 없다. 배포 뒤에 계획이 바뀌어도 배포 때의 입력으로 계산해 남긴다
		assertThat(executedKpi(runThenStop(api, dep.get("deploymentId"), List.of(), false))).isNull();
		assertThat(executedKpi(runThenStop(api, dep.get("deploymentId"), all.subList(0, half), true))).isNotNull();

		// 중지가 저장되는 도중에 실적이 와도 다시 운영 중으로 돌아가지 않는다
		Map<?, ?> last = api.post().uri("/api/operations").body(Map.of("deploymentId", dep.get("deploymentId"))).retrieve().body(Map.class);
		String lastRun = (String) last.get("runId");
		CompletableFuture<?> late = tx.execute(status -> {
			jdbc.update("UPDATE sim_run SET status = 'STOPPED' WHERE run_id = ?", lastRun);
			CompletableFuture<?> sent = CompletableFuture.runAsync(() -> api.post().uri("/api/runs/" + lastRun + "/actuals")
					.body(Map.of("seq", 1, "events", List.of())).retrieve().toBodilessEntity());
			LockSupport.parkNanos(300_000_000L); // 실적이 상태를 읽고 이 저장을 기다리게 한다
			return sent;
		});
		assertThatThrownBy(late::join).hasCauseInstanceOf(HttpClientErrorException.Conflict.class);
		assertThat(jdbc.queryForObject("SELECT status FROM sim_run WHERE run_id = ?", String.class, lastRun)).isEqualTo("STOPPED");
		assertThat(jdbc.queryForObject("SELECT COUNT(*) FROM run_batch WHERE run_id = ?", Integer.class, lastRun)).isZero();
		verifyActiveNotice(stopped, "OPERATION", "STOPPED");
		assertThat(api.get().uri("/api/runs/active").retrieve().toBodilessEntity().getStatusCode().value()).isEqualTo(204);

		Map<?, ?> cellPreview = api.post().uri("/api/previews")
				.body(Map.of("calcId", calcId, "strategyId", "FIFO")).retrieve().body(Map.class);
		String previewId = (String) cellPreview.get("runId");
		api.post().uri("/api/runs/" + previewId + "/actuals").body(Map.of("seq", 1, "events", List.of(
				Map.of("t", 10, "kind", "vehicle.setup", "vehicleId", "v1", "cellId", "TRIM-01", "durationSec", 10),
				Map.of("t", 10, "kind", "vehicle.setup", "vehicleId", "v2", "cellId", "TRIM-02", "durationSec", 10),
				Map.of("t", 20, "kind", "vehicle.cellIn", "vehicleId", "v2", "cellId", "TRIM-02"),
				Map.of("t", 30, "kind", "vehicle.blockStart", "vehicleId", "v3", "cellId", "TRIM-03")
		))).retrieve().toBodilessEntity();
		verify(messaging).convertAndSend(eq("/topic/previews/" + previewId),
				(Object) argThat(payload -> payload instanceof Map<?, ?> notice
						&& notice.get("live") instanceof Map<?, ?> live
						&& Map.of("working", 1, "setup", 1, "blocked", 1, "idle", 9).equals(live.get("cellCounts"))));

		// 운영 중에 기준정보를 바꿔도 이미 시작한 실행의 작업지시·레이아웃은 그대로다
		Map<?, ?> fixed = api.post().uri("/api/operations").body(Map.of("deploymentId", dep.get("deploymentId"))).retrieve().body(Map.class);
		String fixedRun = "/api/runs/" + fixed.get("runId");
		Map<?, ?> ordersBefore = api.get().uri(fixedRun + "/work-orders").retrieve().body(Map.class);
		Map<?, ?> layoutBefore = api.get().uri(fixedRun + "/layout").retrieve().body(Map.class);
		MasterCatalog.StdTimes original = master.stdTimes();
		List<MasterCatalog.BaseTime> longer = original.base().stream()
				.map(b -> new MasterCatalog.BaseTime(b.model(), b.cellType(), b.sec() + 600)).toList();
		master.updateAll(new MasterCatalog.Changes(null, new MasterCatalog.StdTimes(longer, original.optionAdd()), null, null), "시험");
		assertThat(api.get().uri(fixedRun + "/work-orders").retrieve().body(Map.class)).isEqualTo(ordersBefore);
		assertThat(api.get().uri(fixedRun + "/layout").retrieve().body(Map.class)).isEqualTo(layoutBefore);

		// 운영 중에는 계획을 갈아 끼우지 못한다. 끝나면 받을 수 있다
		assertThatThrownBy(() -> api.post().uri("/api/production-plans/import").body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity())
				.isInstanceOf(HttpClientErrorException.Conflict.class);
		api.post().uri("/api/operations/" + fixed.get("operationId") + "/stop").retrieve().toBodilessEntity();
		// 오래된 계산으로는 미리보기도 만들지 않는다
		assertThatThrownBy(() -> api.post().uri("/api/previews").body(pick).retrieve().toBodilessEntity())
				.isInstanceOf(HttpClientErrorException.Conflict.class).hasMessageContaining("OUTDATED");
		master.updateAll(new MasterCatalog.Changes(null, original, null, null), "시험");
		api.post().uri("/api/production-plans/import").body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
	}

	/** 운영을 시작해 실적을 보내고 중지한다. changePlan이면 중지 직전에 그날 계획의 납기를 바꾼다. */
	private String runThenStop(RestClient api, Object deploymentId, List<JsonNode> events, boolean changePlan) {
		Map<?, ?> op = api.post().uri("/api/operations").body(Map.of("deploymentId", deploymentId)).retrieve().body(Map.class);
		String runId = (String) op.get("runId");
		if (!events.isEmpty()) {
			api.post().uri("/api/runs/" + runId + "/actuals").body(Map.of("seq", 1, "events", events)).retrieve().toBodilessEntity();
		}
		if (changePlan) {
			assertThat(jdbc.update("UPDATE production_plan_line SET due_at = TIMESTAMP WITH TIME ZONE '2026-12-15 20:00:00+09:00' "
					+ "WHERE plan_date = '2026-12-15'")).isPositive();
		}
		api.post().uri("/api/operations/" + op.get("operationId") + "/stop").retrieve().toBodilessEntity();
		return runId;
	}

	private static final String PLAN = "/api/production-plans/2026-12-15";

	private static Map<?, ?> forecast(RestClient api) {
		return (Map<?, ?>) api.get().uri(PLAN).retrieve().body(Map.class).get("forecast");
	}

	@SuppressWarnings("unchecked")
	private static List<Map<String, Object>> lines(RestClient api) {
		return (List<Map<String, Object>>) api.get().uri(PLAN).retrieve().body(Map.class).get("items");
	}

	@SuppressWarnings("unchecked")
	private static List<Object> states(RestClient api, Map<String, Object> line) {
		List<Map<String, Object>> vehicles = (List<Map<String, Object>>) api.get().uri(PLAN + "/lines/" + line.get("lineId")).retrieve().body(Map.class).get("vehicles");
		return vehicles.stream().map(v -> v.get("state")).toList();
	}

	private static Object util(RestClient api, String runId) {
		return api.get().uri("/api/stats/cell-util?from=2026-12-15&to=2026-12-15&runId=" + runId).retrieve().body(Map.class);
	}

	private String executedKpi(String runId) {
		return jdbc.queryForObject("SELECT executed_kpi_json FROM sim_run WHERE run_id = ?", String.class, runId);
	}

	private Map<?, ?> today(String now) {
		return (Map<?, ?>) runs.dashboard(master.operation(), OffsetDateTime.parse(now)).get("today");
	}

	private void verifyActiveNotice(Object runId, String kind, String status) {
		verify(messaging, atLeastOnce()).convertAndSend(eq("/topic/runs/active"),
				(Object) argThat(payload -> payload instanceof Map<?, ?> notice
						&& runId.equals(notice.get("runId"))
						&& kind.equals(notice.get("kind"))
				&& status.equals(notice.get("status"))));
	}

	@Test
	void cellIdsAreShownInScreenForm() {
		assertThat(RunEvents.cell("TRIM-02")).isEqualTo("TR-02");
		assertThat(RunEvents.cell("MRG-01")).isEqualTo("CM-01");
		assertThat(RunEvents.cell("CM-01")).isEqualTo("CM-01");
		assertThat(RunService.hm(0)).isEqualTo("06:00");
		assertThat(RunService.hm(16 * 3600 + 30)).isEqualTo("22:01");
	}

	@Test
	void setupIsCountedSeparatelyWithoutChangingExistingCellState() {
		RunEvents.Summary setup = RunEvents.summarize(List.of(
				new RunEvents.Ev(10, "vehicle.setup", "v1", "TR-01", null, 30, null, null, 0)));
		assertThat(setup.cells.get("TR-01").state).isEqualTo("WORKING");
		assertThat(setup.cells.get("TR-01").inSetup).isTrue();

		RunEvents.Summary working = RunEvents.summarize(List.of(
				new RunEvents.Ev(10, "vehicle.setup", "v1", "TR-01", null, 30, null, null, 0),
				new RunEvents.Ev(40, "vehicle.cellIn", "v1", "TR-01", null, 60, null, null, 0)));
		assertThat(working.cells.get("TR-01").expectedEnd).isEqualTo(100);
		assertThat(working.cells.get("TR-01").state).isEqualTo("WORKING");
		assertThat(working.cells.get("TR-01").inSetup).isFalse();
	}
}
