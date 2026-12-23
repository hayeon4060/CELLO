package com.varion.cello.mes.schedule;

import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.DeleteMapping;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PutMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RestController;

@RestController
@RequestMapping("/api/schedule-rules")
public class ScheduleRulesController {
	private final ScheduleRulesService service;

	public ScheduleRulesController(ScheduleRulesService service) {
		this.service = service;
	}

	@GetMapping
	public ScheduleRulesService.Rules get() {
		return service.get();
	}

	@PutMapping
	public ScheduleRulesService.Rules put(@RequestBody ScheduleRulesService.Rules rules) {
		return service.put(rules);
	}

	@DeleteMapping
	public ResponseEntity<Void> delete() {
		service.delete();
		return ResponseEntity.noContent().build();
	}
}
