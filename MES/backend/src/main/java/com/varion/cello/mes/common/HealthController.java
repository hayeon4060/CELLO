package com.varion.cello.mes.common;

import java.util.Map;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.RestController;

/** 프론트·Unreal이 백엔드가 떠 있는지 확인하는 용도. */
@RestController
public class HealthController {

	@GetMapping("/api/health")
	public Map<String, String> health() {
		return Map.of("status", "UP", "service", "cello-mes-backend");
	}
}
