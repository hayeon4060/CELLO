package com.varion.cello.mes.run;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

import com.varion.cello.mes.calculation.CalculationService;

import tools.jackson.databind.JsonNode;
import tools.jackson.databind.ObjectMapper;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class RunApiTests {
	@LocalServerPort int port;
	@Autowired CalculationService calcs;
	@Autowired ObjectMapper mapper;
	@Autowired JdbcTemplate jdbc;

	/** 배포 → 운영 시작 → Unreal이 계산과 똑같이 실행해 보고 → 대시보드·통계가 계획과 같게 나온다. */
	@Test
	void operationFlowFromDeployToStats() {
		RestClient api = RestClient.create("http://localhost:" + port);
		api.post().uri("/api/production-plans/import").body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
		Map<?, ?> calc = api.post().uri("/api/production-plans/2026-12-15/calculations").body(Map.of()).retrieve().body(Map.class);
		String calcId = (String) calc.get("calcId");
		int vehicles = (int) ((Map<?, ?>) calc.get("basis")).get("vehicles");

		assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/deployments")
				.body(Map.of("calcId", calcId, "strategyId", "NOPE")).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		Map<?, ?> dep = api.post().uri("/api/production-plans/2026-12-15/deployments").header("X-User", "%EA%B9%80%EA%B4%80%EB%A6%AC")
				.body(Map.of("calcId", calcId, "strategyId", "SLACK", "ruleSetVersion", "0.5.0-draft", "params", Map.of(), "requiredOrderIds", List.of()))
				.retrieve().body(Map.class);
		assertThat(dep.get("deploymentId")).isEqualTo("DP-20261215-001");
		assertThat(dep.get("deployedBy")).isEqualTo("김관리");
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("reason")).isEqualTo("READY");

		Map<?, ?> op = api.post().uri("/api/operations").body(Map.of("deploymentId", dep.get("deploymentId"))).retrieve().body(Map.class);
		String runId = (String) op.get("runId");
		assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/deployments")
				.body(Map.of("calcId", calcId, "strategyId", "FIFO")).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.Conflict.class);

		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("unrealSilentSec")).isNull();
		Map<?, ?> active = api.get().uri("/api/runs/active").retrieve().body(Map.class);
		assertThat(active.get("runId")).isEqualTo(runId);
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("unrealSilentSec")).isNotNull();
		assertThat(((Map<?, ?>) active.get("strategy")).get("strategyId")).isEqualTo("SLACK");
		List<?> orders = (List<?>) api.get().uri("/api/runs/" + runId + "/work-orders").retrieve().body(Map.class).get("vehicles");
		assertThat(orders).hasSize(vehicles);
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
		assertThat(api.get().uri("/api/operations/current").retrieve().body(Map.class).get("operation")).isNull();
		List<?> pva = api.get().uri("/api/runs/" + runId + "/plan-vs-actual?limit=10").retrieve().body(List.class);
		assertThat(pva).hasSize(Math.min(10, vehicles));
		assertThat(((Map<?, ?>) pva.get(0)).get("diffSec")).isEqualTo(0);
		List<?> stats = api.get().uri("/api/stats/runs?from=2026-12-01&to=2026-12-31").retrieve().body(List.class);
		Map<?, ?> run = (Map<?, ?>) stats.get(0);
		assertThat(run.get("status")).isEqualTo("COMPLETED");
		assertThat(run.get("actualLastCompleteAt")).isEqualTo(run.get("planLastCompleteAt"));
		assertThat(run.get("planOverLimitCount")).isEqualTo(run.get("overLimitCount"));
		Map<?, ?> acc = (Map<?, ?>) api.get().uri("/api/stats/estimate-accuracy?from=2026-12-01&to=2026-12-31").retrieve().body(List.class).get(0);
		assertThat(acc.get("completeDiffMin")).isEqualTo(0);
		List<?> cells = (List<?>) api.get().uri("/api/stats/cell-util?from=2026-12-15&to=2026-12-15").retrieve().body(Map.class).get("cells");
		assertThat(cells).isNotEmpty();
		assertThat(((Map<?, ?>) cells.get(0)).get("cellId").toString()).matches("[A-Z]{2}-\\d\\d");
		assertThat(api.get().uri("/api/stats/lead-time?from=2026-12-15&to=2026-12-15").retrieve().body(List.class)).isNotEmpty();
		assertThat(api.get().uri("/api/dashboard/summary").retrieve().body(Map.class).get("operationState")).isNotNull();

		// 중간에 중지해도 그때까지의 실행 KPI가 남는다(finished=false)
		String stopped = runThenStop(api, dep.get("deploymentId"), all.subList(0, half), false);
		Map<String, Object> row = jdbc.queryForMap("SELECT * FROM sim_run WHERE run_id = ?", stopped);
		assertThat(row.get("status")).isEqualTo("STOPPED");
		assertThat(row.get("stop_reason")).isEqualTo("USER");
		Map<String, Object> partial = mapper.readValue((String) row.get("executed_kpi_json"), Map.class);
		assertThat(partial.get("finished")).isEqualTo(false);
		assertThat(partial.get("vehicles")).isEqualTo(vehicles);

		// 실적이 없거나, 계산 뒤에 계획이 바뀌었으면 실행 KPI를 저장하지 않는다
		assertThat(executedKpi(runThenStop(api, dep.get("deploymentId"), List.of(), false))).isNull();
		assertThat(executedKpi(runThenStop(api, dep.get("deploymentId"), all.subList(0, half), true))).isNull();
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

	private String executedKpi(String runId) {
		return jdbc.queryForObject("SELECT executed_kpi_json FROM sim_run WHERE run_id = ?", String.class, runId);
	}

	@Test
	void cellIdsAreShownInScreenForm() {
		assertThat(RunEvents.cell("TRIM-02")).isEqualTo("TR-02");
		assertThat(RunEvents.cell("MRG-01")).isEqualTo("CM-01");
		assertThat(RunEvents.cell("CM-01")).isEqualTo("CM-01");
		assertThat(RunService.hm(0)).isEqualTo("06:00");
		assertThat(RunService.hm(16 * 3600 + 30)).isEqualTo("22:01");
	}
}
