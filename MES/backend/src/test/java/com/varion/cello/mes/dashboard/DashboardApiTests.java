package com.varion.cello.mes.dashboard;

import static org.assertj.core.api.Assertions.assertThat;

import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.web.client.RestClient;

import com.varion.cello.mes.plans.DailyPlanImport;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class DashboardApiTests {

	@LocalServerPort
	int port;

	@Autowired
	DailyPlanImport dailyImport;

	@Test
	void failedAutoImportBecomesNewestAlert() {
		RestClient api = RestClient.create("http://localhost:" + port);
		dailyImport.importToday(); // 테스트 자료엔 오늘 ERP 파일이 없다
		List<?> alerts = api.get().uri("/api/dashboard/alerts?limit=1").retrieve().body(List.class);
		assertThat(alerts).hasSize(1);
		assertThat(((Map<?, ?>) alerts.getFirst()).get("kind")).isEqualTo("erpImportFailed");
	}
}
