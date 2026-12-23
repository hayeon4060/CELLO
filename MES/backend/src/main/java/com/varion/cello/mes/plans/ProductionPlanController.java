package com.varion.cello.mes.plans;

import java.time.LocalDate;
import java.util.Map;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

import com.varion.cello.mes.run.RunService;

@RestController
@RequestMapping("/api")
public class ProductionPlanController {

	public record ImportRequest(LocalDate planDate) {}

	private final ProductionPlanService plans;
	private final RunService runs;

	public ProductionPlanController(ProductionPlanService plans, RunService runs) {
		this.plans = plans;
		this.runs = runs;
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
		return runs.planView(planDate);
	}

	@GetMapping("/production-plans/{planDate}/lines/{lineId}")
	public Map<String, Object> line(@PathVariable LocalDate planDate, @PathVariable String lineId) {
		return runs.planLine(planDate, lineId);
	}
}
