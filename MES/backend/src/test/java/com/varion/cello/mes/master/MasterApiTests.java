package com.varion.cello.mes.master;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
class MasterApiTests {

	@LocalServerPort
	int port;

	@Autowired
	MasterCatalog catalog;

	private RestClient client() {
		return RestClient.create("http://localhost:" + port);
	}

	@Test
	void initialMasterDataAndOptionTimeAreUsable() {
		List<?> models = client().get().uri("/api/master/models").retrieve().body(List.class);
		Map<?, ?> operation = client().get().uri("/api/master/operation").retrieve().body(Map.class);
		Map<?, ?> times = client().get().uri("/api/master/std-times").retrieve().body(Map.class);

		assertThat(models).hasSize(8);
		assertThat(operation.get("agvSpeedMps")).isEqualTo(0.4);
		assertThat((List<?>) times.get("base")).hasSize(40);
		assertThat(catalog.standardSeconds("C", List.of("ADAS"), "FX")).isEqualTo(14 * 60 + 600);

		client().post().uri("/api/master/models").body(Map.of(
				"model", "Z99", "name", "시험 차종", "powertrain", "EV",
				"processFlow", MasterCatalog.FLOW)).retrieve().body(Map.class);
		Map<?, ?> created = client().get().uri("/api/master/models/Z99").retrieve().body(Map.class);
		assertThat(created.get("name")).isEqualTo("시험 차종");
	}

	@Test
	void dryRunDoesNotSaveAndInvalidSettingsDoNotChangeVersion() {
		RestClient api = client();
		Map<?, ?> first = api.get().uri("/api/master/version").retrieve().body(Map.class);
		Map<String, Object> operation = new LinkedHashMap<>(
				api.get().uri("/api/master/operation").retrieve().body(Map.class));
		operation.put("seed", 43);

		Map<?, ?> preview = api.put().uri("/api/master/operation?dryRun=true")
				.body(operation).retrieve().body(Map.class);
		Map<?, ?> afterPreview = api.get().uri("/api/master/version").retrieve().body(Map.class);
		assertThat(preview.get("affected")).isNotNull();
		assertThat(afterPreview.get("masterVersion")).isEqualTo(first.get("masterVersion"));

		operation.put("agvSpeedMps", -1);
		assertThatThrownBy(() -> api.put().uri("/api/master/operation").body(operation).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		Map<?, ?> afterBadRequest = api.get().uri("/api/master/version").retrieve().body(Map.class);
		assertThat(afterBadRequest.get("masterVersion")).isEqualTo(first.get("masterVersion"));

		operation.put("agvSpeedMps", 0.4);
		Map<?, ?> saved = api.put().uri("/api/master/operation")
				.header("X-User", "%ED%95%98%EC%97%B0").body(operation).retrieve().body(Map.class);
		assertThat(((Number) saved.get("masterVersion")).longValue())
				.isEqualTo(((Number) first.get("masterVersion")).longValue() + 1);
		Map<?, ?> version = api.get().uri("/api/master/version").retrieve().body(Map.class);
		assertThat(version.get("savedBy")).isEqualTo("하연");
	}
}
