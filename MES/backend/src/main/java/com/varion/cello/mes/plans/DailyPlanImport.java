package com.varion.cello.mes.plans;

import java.time.LocalDate;
import java.time.ZoneId;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.scheduling.annotation.Scheduled;
import org.springframework.stereotype.Component;

/** 시연용 ERP 파일이 준비된 날짜의 계획을 한국 시간 자정에 수신한다. */
@Component
public class DailyPlanImport {

	private static final Logger log = LoggerFactory.getLogger(DailyPlanImport.class);
	private static final ZoneId KOREA = ZoneId.of("Asia/Seoul");

	private final ProductionPlanService plans;

	public DailyPlanImport(ProductionPlanService plans) {
		this.plans = plans;
	}

	@Scheduled(cron = "${cello.erp.import-cron}", zone = "Asia/Seoul")
	public void importToday() {
		LocalDate today = LocalDate.now(KOREA);
		try {
			ProductionPlanService.ImportResult result = plans.importPlan(today);
			log.info("ERP 계획 자동 수신: date={}, revision={}, lines={}, errors={}",
					today, result.revision(), result.lines(), result.errors().size());
		} catch (RuntimeException e) {
			// 없는 더미 파일이나 잘못된 계획 때문에 서버 전체가 중단되지 않도록 한다.
			log.warn("ERP 계획 자동 수신 실패: date={}, reason={}", today, e.getMessage(), e);
		}
	}
}
