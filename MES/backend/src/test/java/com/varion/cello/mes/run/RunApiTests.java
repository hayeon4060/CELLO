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
