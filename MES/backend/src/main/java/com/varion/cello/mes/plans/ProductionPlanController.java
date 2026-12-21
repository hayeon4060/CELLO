package com.varion.cello.mes.plans;

import java.time.LocalDate;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

@RestController
@RequestMapping("/api")
public class ProductionPlanController {

	public record ImportRequest(LocalDate planDate) {}

	private final ProductionPlanService plans;

	public ProductionPlanController(ProductionPlanService plans) {
		this.plans = plans;
	}

	@GetMapping("/erp/production-plans")
	public ErpPlanSource.SourcePlan erpPlan(@RequestParam LocalDate date) {
		return plans.erpPlan(date);
	}

	@PostMapping("/production-plans/import")
	public ProductionPlanService.ImportResult importPlan(@RequestBody ImportRequest request) {
		if (request == null || request.planDate() == null) {
			throw new IllegalArgumentException("planDate는 필수입니다");
		}
		return plans.importPlan(request.planDate());
	}

	@GetMapping("/production-plans/{planDate}")
	public ProductionPlanService.PlanView plan(@PathVariable LocalDate planDate) {
		return plans.plan(planDate);
	}

	@GetMapping("/production-plans/{planDate}/lines/{lineId}")
	public ProductionPlanService.PlanLine line(@PathVariable LocalDate planDate, @PathVariable String lineId) {
		return plans.line(planDate, lineId);
	}
}
