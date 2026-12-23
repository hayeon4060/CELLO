package com.varion.cello.mes.run;

import java.time.Duration;
import java.time.LocalDate;
import java.time.LocalTime;
import java.time.OffsetDateTime;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.scheduling.annotation.Scheduled;
import org.springframework.stereotype.Component;

import com.varion.cello.mes.calculation.CalculationService;
import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.dashboard.DashboardAlerts;
import com.varion.cello.mes.master.MasterCatalog;

/** 선택 마감(기본 05:50)까지 배포한 안이 없으면 기본 목적의 안을 배포한다. 납기에 늦는 안은 배포하지 않고 승인이 필요하다고 알린다. */
@Component
public class AutoDeploy {
	private static final Logger log = LoggerFactory.getLogger(AutoDeploy.class);
	private static final Duration WINDOW = Duration.ofMinutes(10); // 마감 때 서버가 잠깐 꺼져 있던 것만 봐준다. 낮에 서버를 켰다고 배포하지 않는다

	private final RunService runs;
	private final CalculationService calcs;
	private final MasterCatalog master;
	private final DashboardAlerts alerts;
	private String handled; // 이미 처리한 날짜와 마감 시각

	public AutoDeploy(RunService runs, CalculationService calcs, MasterCatalog master, DashboardAlerts alerts) {
		this.runs = runs;
		this.calcs = calcs;
		this.master = master;
		this.alerts = alerts;
	}

	@Scheduled(cron = "${cello.plan.auto-deploy-cron}", zone = "Asia/Seoul")
	public void tick() {
		check(OffsetDateTime.now(RunService.KST));
	}

	synchronized void check(OffsetDateTime now) {
		LocalDate today = now.toLocalDate();
		String deadline = master.operation().selectDeadline();
		Duration past = Duration.between(LocalTime.parse(deadline), now.toLocalTime());
		String key = today + " " + deadline;
		if (past.isNegative() || past.compareTo(WINDOW) >= 0 || key.equals(handled)) return;
		handled = key;
		if (!runs.deployments(today).isEmpty()) return;
		String objective = master.operation().defaultObjective();
		String label = RunService.LABEL.getOrDefault(objective, objective);
		try {
			RunService.Deployment d = runs.autoDeploy(today, calcId(today, objective), objective);
			if (d == null) return;
			log.info("자동 배포: {} {}", d.deploymentId(), objective);
			alerts.add("autoDeployed", "%s 자동 배포 · %s".formatted(deadline, label), null);
		} catch (ApiException e) {
			if ("PLAN_NOT_FOUND".equals(e.code())) return; // 그날 계획이 없으면 배포할 것도 없다. 못 받은 것은 ERP 수신 알림이 알린다
			boolean approval = "APPROVAL_REQUIRED".equals(e.code());
			log.warn("자동 배포 안 함: date={}, reason={}", today, e.getMessage());
			alerts.add(approval ? "approvalRequired" : "autoDeployFailed",
					"%s 자동 배포 안 함 · %s · %s".formatted(deadline, label, e.getMessage()), null);
		} catch (Exception e) {
			log.warn("자동 배포 실패: date={}", today, e);
			alerts.add("autoDeployFailed", "%s 자동 배포 실패 · %s".formatted(deadline, e.getMessage()), null);
		}
	}

	/** 그날 마지막 계산을 쓴다. 없거나 오래됐거나 기본 목적이 빠졌으면 기본 조건으로 다시 계산한다. */
	private String calcId(LocalDate date, String objective) throws java.io.IOException {
		try {
			CalculationService.Calculation last = calcs.latest(date);
			if (!last.outdated() && last.rows().stream().anyMatch(r -> r.strategyId().equals(objective))) return last.calcId();
		} catch (ApiException e) {
			// 아직 계산한 적이 없다
		}
		return calcs.calculate(date, null).calcId();
	}
}
