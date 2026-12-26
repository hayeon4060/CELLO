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
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.web.client.HttpClientErrorException;
import org.springframework.web.client.RestClient;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
class MasterApiTests {

	@LocalServerPort
	int port;

	@Autowired
	MasterCatalog catalog;

	@Autowired
	JdbcTemplate jdbc;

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
		assertThat(catalog.stdTimes().base()).contains(new MasterCatalog.BaseTime("C", "FX", 14 * 60));
		assertThat(catalog.stdTimes().optionAdd()).contains(new MasterCatalog.OptionAdd("ADAS", "FX", null, 600));

		client().post().uri("/api/master/models").body(Map.of(
				"model", "Z99", "name", "시험 차종", "powertrain", "EV",
				"processFlow", MasterCatalog.FLOW)).retrieve().body(Map.class);
		Map<?, ?> created = client().get().uri("/api/master/models/Z99").retrieve().body(Map.class);
		assertThat(created.get("name")).isEqualTo("시험 차종");
		jdbc.update("DELETE FROM vehicle_model WHERE model = 'Z99'"); // 시험끼리 DB를 같이 써서, 시간 없는 차종이 남으면 다른 시험의 저장이 막힌다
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

	@Test
	void savesEverythingOrNothing() {
		RestClient api = client();
		long before = catalog.version().masterVersion();
		MasterCatalog.StdTimes times = catalog.stdTimes();
		List<MasterCatalog.BaseTime> changed = times.base().stream().map(b -> "A".equals(b.model()) && "TR".equals(b.cellType())
				? new MasterCatalog.BaseTime("A", "TR", b.sec() + 60) : b).toList();
		MasterCatalog.StdTimes next = new MasterCatalog.StdTimes(changed, times.optionAdd());
		MasterCatalog.Operation op = catalog.operation();
		MasterCatalog.Operation bad = new MasterCatalog.Operation(op.agvCount(), op.agvSpeedMps(), op.shifts(), 5, op.seed(),
				op.bufferSize(), op.selectDeadline(), op.defaultObjective(), op.scoreWeights());

		assertThatThrownBy(() -> api.put().uri("/api/master").body(new MasterCatalog.Changes(null, next, null, bad)).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		assertThat(catalog.stdTimes()).isEqualTo(times);
		assertThat(catalog.version().masterVersion()).isEqualTo(before);

		// 새 차종은 시간이 없으면 남지 않는다
		MasterCatalog.Model model = new MasterCatalog.Model("Y", "시험", "EV", MasterCatalog.FLOW, null);
		assertThatThrownBy(() -> api.put().uri("/api/master").body(new MasterCatalog.Changes(model, times, null, null)).retrieve().body(Map.class))
				.isInstanceOf(HttpClientErrorException.BadRequest.class);
		assertThat(catalog.models()).noneMatch(m -> "Y".equals(m.model()));

		Map<?, ?> saved = api.put().uri("/api/master").body(new MasterCatalog.Changes(null, next, null, op)).retrieve().body(Map.class);
		assertThat(((Number) saved.get("masterVersion")).longValue()).isEqualTo(before + 1);
		assertThat(catalog.stdTimes()).isEqualTo(next);
		catalog.updateAll(new MasterCatalog.Changes(null, times, null, null), "시험");
	}
}
