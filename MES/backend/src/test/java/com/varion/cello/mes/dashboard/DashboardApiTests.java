package com.varion.cello.mes.dashboard;

import static org.assertj.core.api.Assertions.assertThat;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.BDDMockito.given;

import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.test.context.bean.override.mockito.MockitoBean;
import org.springframework.web.client.RestClient;

import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.plans.DailyPlanImport;
import com.varion.cello.mes.plans.ErpPlanSource;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class DashboardApiTests {

	@LocalServerPort
	int port;

	@Autowired
	DailyPlanImport dailyImport;

	@MockitoBean
	ErpPlanSource erp;

	@Test
	void failedAutoImportBecomesNewestAlert() {
		RestClient api = RestClient.create("http://localhost:" + port);
		// 시험 자료에 오늘 날짜 파일이 있어도 결과가 같도록 파일 없음을 직접 만든다
		given(erp.load(any())).willThrow(ApiException.notFound("ERP_PLAN", "today"));
		dailyImport.importToday();
		List<?> alerts = api.get().uri("/api/dashboard/alerts?limit=1").retrieve().body(List.class);
		assertThat(alerts).hasSize(1);
		assertThat(((Map<?, ?>) alerts.getFirst()).get("kind")).isEqualTo("erpImportFailed");
	}
}
