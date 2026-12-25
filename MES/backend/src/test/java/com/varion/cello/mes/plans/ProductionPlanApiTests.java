package com.varion.cello.mes.plans;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
class ProductionPlanApiTests {

	@LocalServerPort
	int port;

	@Test
	void importsValidErpLinesAndTracksRevision() {
		RestClient api = RestClient.create("http://localhost:" + port);
		assertThatThrownBy(() -> api.post().uri("/api/production-plans/import")
				.body(Map.of()).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		assertThatThrownBy(() -> api.get().uri("/api/production-plans/2026-12-15")
				.retrieve().body(Map.class)).isInstanceOf(HttpClientErrorException.NotFound.class);

		Map<?, ?> source = api.get().uri("/api/erp/production-plans?date=2026-12-15")
				.retrieve().body(Map.class);
		assertThat((List<?>) source.get("lines")).hasSize(3);

		Map<?, ?> result = api.post().uri("/api/production-plans/import")
				.body(Map.of("planDate", "2026-12-15")).retrieve().body(Map.class);
		assertThat(result.get("lines")).isEqualTo(2);
		assertThat(result.get("vehicles")).isEqualTo(5);
		assertThat((List<?>) result.get("errors")).hasSize(1);

		Map<?, ?> plan = api.get().uri("/api/production-plans/2026-12-15").retrieve().body(Map.class);
		assertThat((List<?>) plan.get("items")).hasSize(2);
		assertThat(((Map<?, ?>) plan.get("total")).get("vehicles")).isEqualTo(5);
		Map<?, ?> line = api.get().uri("/api/production-plans/2026-12-15/lines/SO-24121501")
				.retrieve().body(Map.class);
		assertThat((List<?>) line.get("vehicles")).hasSize(3);
		assertThat(line.get("status")).isEqualTo("PLANNED");

		Map<?, ?> again = api.post().uri("/api/production-plans/import")
				.body(Map.of("planDate", "2026-12-15")).retrieve().body(Map.class);
		assertThat(again.get("revision")).isEqualTo(2);
	}

	@Test
	void rejectsErpFileWhosePlanDateDoesNotMatchRequestedDate() {
		RestClient api = RestClient.create("http://localhost:" + port);
		assertThatThrownBy(() -> api.get().uri("/api/erp/production-plans?date=2099-01-01")
				.retrieve().body(Map.class)).isInstanceOf(HttpClientErrorException.BadRequest.class);
		assertThatThrownBy(() -> api.post().uri("/api/production-plans/import")
				.body(Map.of("planDate", "2099-01-01")).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
	}

	@Test
	void comparesDueDateInKoreanTime() {
		RestClient api = RestClient.create("http://localhost:" + port);
		Map<?, ?> result = api.post().uri("/api/production-plans/import")
				.body(Map.of("planDate", "2099-01-05")).retrieve().body(Map.class);
		assertThat(result.get("lines")).isEqualTo(3);
		assertThat((List<?>) result.get("errors")).singleElement()
				.satisfies(e -> assertThat(((Map<?, ?>) e).get("lineId")).isEqualTo("WRONG-DATE"));
	}
}
