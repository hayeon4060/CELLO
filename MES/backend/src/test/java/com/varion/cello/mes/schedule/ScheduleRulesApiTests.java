package com.varion.cello.mes.schedule;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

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

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class ScheduleRulesApiTests {
	@LocalServerPort int port;
	@Autowired JdbcTemplate jdbc;

	@Test
	void savesOverwritesAndDeletesTheSingleFactoryRule() {
		RestClient api = RestClient.create("http://localhost:" + port);
		assertThatThrownBy(() -> api.get().uri("/api/schedule-rules").retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.NotFound.class);

		Map<String, Object> first = Map.of(
				"objectives", List.of("MAKESPAN", "SLACK", "SETUP", "BALANCE"),
				"limits", Map.of("latestCompleteAt", "21:30", "minSlackMin", 60,
						"maxSetupCount", 25, "maxCellUtilSpreadPct", 10),
				"ruleVersion", "0.5.0-draft");
		assertThat(api.put().uri("/api/schedule-rules").body(first).retrieve().body(Map.class)).isEqualTo(first);
		assertThat(api.get().uri("/api/schedule-rules").retrieve().body(Map.class)).isEqualTo(first);
		assertThat(jdbc.queryForObject("SELECT COUNT(*) FROM schedule_rules", Integer.class)).isEqualTo(1);

		Map<String, Object> second = Map.of(
				"objectives", List.of("SETUP"),
				"limits", Map.of("latestCompleteAt", "22:00", "minSlackMin", 0,
						"maxSetupCount", 20, "maxCellUtilSpreadPct", 5),
				"ruleVersion", "0.5.0-draft");
		api.put().uri("/api/schedule-rules").body(second).retrieve().toBodilessEntity();
		assertThat(api.get().uri("/api/schedule-rules").retrieve().body(Map.class)).isEqualTo(second);
		assertThat(jdbc.queryForObject("SELECT COUNT(*) FROM schedule_rules", Integer.class)).isEqualTo(1);

		assertThatThrownBy(() -> api.put().uri("/api/schedule-rules")
				.body(Map.of("objectives", List.of("FIFO"), "limits", second.get("limits"),
						"ruleVersion", "0.5.0-draft")).retrieve().toBodilessEntity())
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		assertThat(api.get().uri("/api/schedule-rules").retrieve().body(Map.class)).isEqualTo(second);

		// 정하지 않은 목표는 null로 남고 0은 목표다
		api.put().uri("/api/schedule-rules").body(Map.of("objectives", List.of("SETUP"),
				"limits", Map.of("maxSetupCount", 0), "ruleVersion", "0.5.0-draft")).retrieve().toBodilessEntity();
		Map<?, ?> limits = (Map<?, ?>) api.get().uri("/api/schedule-rules").retrieve().body(Map.class).get("limits");
		assertThat(limits.get("maxSetupCount")).isEqualTo(0);
		assertThat(limits.get("latestCompleteAt")).isNull();

		assertThat(api.delete().uri("/api/schedule-rules").retrieve().toBodilessEntity().getStatusCode().value())
				.isEqualTo(204);
		assertThatThrownBy(() -> api.get().uri("/api/schedule-rules").retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.NotFound.class);
	}
}
