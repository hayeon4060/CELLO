package com.varion.cello.mes.calculation;

import java.time.LocalDate;
import java.util.List;
import java.util.Map;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

@RestController
@RequestMapping("/api")
public class CalculationController {
    public record StrategyInput(String strategyId, String ruleSetVersion, Map<String, Double> params) {}
    public record CalculateRequest(List<StrategyInput> strategies, List<String> requiredOrderIds, Map<String, Object> limits) {
        public CalculateRequest(List<StrategyInput> strategies, List<String> requiredOrderIds) {
            this(strategies, requiredOrderIds, null);
        }
    }

    private final CalculationService service;

    public CalculationController(CalculationService service) {
        this.service = service;
    }

    @PostMapping("/production-plans/{planDate}/calculations")
    public CalculationService.Calculation calculate(@PathVariable LocalDate planDate,
            @RequestBody(required = false) CalculateRequest request) throws java.io.IOException {
        return service.calculate(planDate, request);
    }

    @GetMapping("/calculations/{calcId}")
    public CalculationService.Calculation calculation(@PathVariable String calcId) {
        return service.get(calcId);
    }

    @GetMapping("/calculations/latest")
    public CalculationService.Calculation latest(@RequestParam LocalDate planDate) {
        return service.latest(planDate);
    }
}
