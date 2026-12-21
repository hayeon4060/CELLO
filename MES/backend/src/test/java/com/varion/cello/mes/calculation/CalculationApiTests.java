package com.varion.cello.mes.calculation;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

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
