package com.varion.cello.mes.run;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.jdbc.core.JdbcTemplate;

import com.varion.cello.mes.calculation.CalculationController;
import com.varion.cello.mes.calculation.CalculationService;
import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.dashboard.DashboardAlerts;
import com.varion.cello.mes.master.MasterCatalog;
import com.varion.cello.mes.plans.ProductionPlanService;

@SpringBootTest
class AutoDeployTests {
	private static final LocalDate DAY = LocalDate.of(2026, 12, 15);
	@Autowired RunService runs;
	@Autowired CalculationService calcs;
	@Autowired ProductionPlanService plans;
	@Autowired DashboardAlerts alerts;
	@Autowired MasterCatalog master;
	@Autowired JdbcTemplate jdbc;
	private AutoDeploy auto;

	@BeforeEach
	void fresh() {
		auto = new AutoDeploy(runs, calcs, master, alerts);
	}

	@AfterEach
	void clean() {
		jdbc.update("DELETE FROM deployment WHERE plan_date = '2026-12-15'"); // DB는 다른 시험과 같이 쓴다
		plans.importPlan(DAY);
	}

	@Test
	void deploysTheDefaultObjectiveOnceAtTheDeadline() {
		plans.importPlan(DAY);
		auto.check(at("05:49:59"));
		auto.check(at("06:00:00")); // 늦게 켠 서버는 배포하지 않는다
		assertThat(runs.deployments(DAY)).isEmpty();

		auto.check(at("05:50:00"));
		auto.check(at("05:51:00"));
		assertThat(runs.deployments(DAY)).singleElement().satisfies(d -> {
			assertThat(d.method()).isEqualTo("AUTO");
			assertThat(d.strategyId()).isEqualTo("MAKESPAN");
			assertThat(d.approvedLateCount()).isNull();
		});
		assertThat(alerts.recent(1).getFirst().kind()).isEqualTo("autoDeployed");
	}

	@Test
	void staysQuietWithoutPlanAndKeepsAManualDeployment() throws Exception {
		int before = alerts.recent(100).size();
		auto.check(OffsetDateTime.parse("2026-12-20T05:50:00+09:00")); // 계획이 없는 날
		assertThat(alerts.recent(100)).hasSize(before);

		plans.importPlan(DAY);
		CalculationService.Calculation calc = calcs.calculate(DAY, null);
		runs.deploy(DAY, request(calc, calc.rows().getFirst(), true), "김관리");
		assertThat(runs.autoDeploy(DAY, calc.calcId(), "MAKESPAN")).isNull(); // 자동 계산 중에 사람이 먼저 배포했다
		assertThat(runs.deployments(DAY)).singleElement().satisfies(d -> assertThat(d.method()).isEqualTo("MANUAL"));
	}

	@Test
	void latePlanNeedsApproval() throws Exception {
		plans.importPlan(DAY);
		String required = plans.plan(DAY).items().getFirst().lineId();
		jdbc.update("UPDATE production_plan_line SET due_at = TIMESTAMP WITH TIME ZONE '2026-12-15 06:10:00+09:00' WHERE plan_date = '2026-12-15'");
		CalculationService.Calculation calc = calcs.calculate(DAY, new CalculationController.CalculateRequest(null, List.of(required)));
		CalculationService.Row row = calc.rows().getFirst();
		assertThat(row.late()).hasSize(plans.plan(DAY).items().size()).allSatisfy(l -> assertThat(l.maxLateSec()).isPositive());
		assertThat(row.late().stream().mapToInt(CalculationService.LateOrder::vehicles).sum()).isEqualTo(((Number) row.kpi().get("lateCount")).intValue());
		assertThat(row.required().get("status")).isEqualTo("PROVEN_IMPOSSIBLE");

		auto.check(at("05:52:00")); // 승인할 사람이 없으니 배포하지 않고 알린다
		assertThat(runs.deployments(DAY)).isEmpty();
		assertThat(alerts.recent(1).getFirst().kind()).isEqualTo("approvalRequired");

		assertThatThrownBy(() -> runs.deploy(DAY, request(calc, row, null), "김관리"))
				.isInstanceOfSatisfying(ApiException.class, e -> assertThat(e.code()).isEqualTo("APPROVAL_REQUIRED"));
		RunService.Deployment d = runs.deploy(DAY, request(calc, row, true), "김관리");
		assertThat(d.approvedLateCount()).isEqualTo(((Number) row.kpi().get("lateCount")).intValue());
		assertThat(d.deployedBy()).isEqualTo("김관리");
		assertThat(d.requiredOrderIds()).containsExactly(required);
	}

	private static RunService.DeployRequest request(CalculationService.Calculation calc, CalculationService.Row row, Boolean approved) {
		return new RunService.DeployRequest(calc.calcId(), row.strategyId(), null, Map.of(), null, approved);
	}

	private static OffsetDateTime at(String time) {
		return OffsetDateTime.parse(DAY + "T" + time + "+09:00");
	}
}
