package com.varion.cello.mes.calculation;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.HashMap;
import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class CalculationApiTests {
    @LocalServerPort int port;

    @Test
    void calculatesFromImportedPlanAndMarksOldResultOutdated() {
        RestClient api = RestClient.create("http://localhost:" + port);
        api.post().uri("/api/production-plans/import")
                .body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();

        Map<?, ?> result = api.post().uri("/api/production-plans/2026-12-15/calculations")
                .body(Map.of()).retrieve().body(Map.class);
        assertThat(((Map<?, ?>) result.get("basis")).get("vehicles")).isEqualTo(5);
        List<?> rows = (List<?>) result.get("rows");
        assertThat(rows).hasSize(5);
        assertThat(((Map<?, ?>) rows.get(0)).get("strategyId")).isEqualTo("FIFO");
        assertThat(((Map<?, ?>) ((Map<?, ?>) rows.get(0)).get("kpi")).get("completed")).isEqualTo(5);
        String id = (String) result.get("calcId");
        assertThat(api.get().uri("/api/calculations/" + id).retrieve().body(Map.class).get("outdated"))
                .isEqualTo(false);

        api.post().uri("/api/production-plans/import")
                .body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
        assertThat(api.get().uri("/api/calculations/latest?planDate=2026-12-15")
                .retrieve().body(Map.class).get("outdated")).isEqualTo(true);
    }

    @Test
    void acceptsRuleVersionsWithTheirOwnParamsOnly() {
        RestClient api = RestClient.create("http://localhost:" + port);
        api.post().uri("/api/production-plans/import")
                .body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();

        assertThat(version(calculate(api, "MAKESPAN", null, Map.of()))).isEqualTo("0.5.0-draft");
        assertThat(version(calculate(api, "MAKESPAN", "0.3.0-draft", Map.of()))).isEqualTo("0.3.0-draft");
        assertThat(version(calculate(api, "MAKESPAN", "0.4.0-draft", Map.of("dueGuard", 1)))).isEqualTo("0.4.0-draft");
        Map<?, ?> v05 = calculate(api, "MAKESPAN", "0.5.0-draft", Map.of("bnPlan", 1, "planMarginSec", 3600));
        assertThat(version(v05)).isEqualTo("0.5.0-draft");
        assertThat(v05.get("status")).isEqualTo("OK");

        // 다른 버전의 파라미터가 섞이면 Unreal이 거부하므로 서버도 거부한다.
        assertRejected(api, "MAKESPAN", "0.3.0-draft", Map.of("dueGuard", 1));
        assertRejected(api, "MAKESPAN", "0.4.0-draft", Map.of("bnPlan", 1));
        assertRejected(api, "SETUP", "0.5.0-draft", Map.of("bnPlan", 1));
        assertRejected(api, "MAKESPAN", "0.5.0-draft", Map.of("bnPos_0", 1));
    }

    private static Map<?, ?> calculate(RestClient api, String strategyId, String ruleSetVersion, Map<String, Object> params) {
        Map<String, Object> strategy = new HashMap<>(Map.of("strategyId", strategyId, "params", params));
        if (ruleSetVersion != null) strategy.put("ruleSetVersion", ruleSetVersion);
        Map<?, ?> result = api.post().uri("/api/production-plans/2026-12-15/calculations")
                .body(Map.of("strategies", List.of(strategy))).retrieve().body(Map.class);
        return (Map<?, ?>) ((List<?>) result.get("rows")).get(0);
    }

    private static void assertRejected(RestClient api, String strategyId, String ruleSetVersion, Map<String, Object> params) {
        assertThatThrownBy(() -> calculate(api, strategyId, ruleSetVersion, params))
                .isInstanceOf(HttpClientErrorException.BadRequest.class);
    }

    private static Object version(Map<?, ?> row) {
        return row.get("ruleSetVersion");
    }

    @Test
    void respondsToGoalChangesAndPreservesInputHash() {
        RestClient api = RestClient.create("http://localhost:" + port);
        api.post().uri("/api/production-plans/import")
                .body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
        String path = "/api/production-plans/2026-12-15/calculations";
        var strategies = List.of(Map.of("strategyId", "FIFO"));
        Map<?, ?> baseline = api.post().uri(path).body(Map.of("strategies", strategies))
                .retrieve().body(Map.class);
        Map<?, ?> limited = api.post().uri(path)
                .body(Map.of("strategies", strategies, "limits", Map.of("latestCompleteAt", "06:00", "maxSetupCount", 0)))
                .retrieve().body(Map.class);
        assertThat(limited.get("calcId")).isNotEqualTo(baseline.get("calcId"));
        assertThat(limited.get("inputHash")).isEqualTo(baseline.get("inputHash"));
        Map<?, ?> row = (Map<?, ?>) ((List<?>) limited.get("rows")).getFirst();
        assertThat(row.get("status")).isEqualTo("OK");
        assertThat(((Map<?, ?>) row.get("goalEvaluation")).get("status")).isEqualTo("NOT_MET");
        assertThatThrownBy(() -> api.post().uri(path).body(Map.of("limits", Map.of("maxSetupCount", "0")))
                .retrieve().body(Map.class)).isInstanceOf(HttpClientErrorException.BadRequest.class);
    }

    @Test
    void rejectsUnknownRequiredOrderAndRuleVersion() {
        RestClient api = RestClient.create("http://localhost:" + port);
        api.post().uri("/api/production-plans/import")
                .body(Map.of("planDate", "2026-12-15")).retrieve().toBodilessEntity();
        assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/calculations")
                .body(Map.of("requiredOrderIds", List.of("missing"))).retrieve().body(Map.class))
                .isInstanceOf(HttpClientErrorException.BadRequest.class);
        assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/calculations")
                .body(Map.of("strategies", List.of(Map.of("strategyId", "FIFO", "ruleSetVersion", "old"))))
                .retrieve().body(Map.class)).isInstanceOf(HttpClientErrorException.BadRequest.class);
        assertThatThrownBy(() -> api.post().uri("/api/production-plans/2026-12-15/calculations")
                .body(Map.of("strategies", List.of(Map.of("strategyId", "SLACK", "params", Map.of("typo", 1)))))
                .retrieve().body(Map.class)).isInstanceOf(HttpClientErrorException.BadRequest.class);
    }
}
