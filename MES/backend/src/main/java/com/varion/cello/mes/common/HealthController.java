package com.varion.cello.mes.common;

import java.util.Map;

import org.springframework.dao.DataAccessException;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.RestController;

/** 프론트·Unreal이 백엔드가 떠 있는지 확인하는 용도. */
@RestController
public class HealthController {
	private final JdbcTemplate jdbc;

	public HealthController(JdbcTemplate jdbc) {
		this.jdbc = jdbc;
	}

	@GetMapping("/api/health")
	public Map<String, String> health() {
		String database;
		try {
			jdbc.queryForObject("SELECT 1", Integer.class);
			database = "UP";
		} catch (DataAccessException e) {
			// DB가 죽어도 500 대신 DOWN을 돌려줘야 프론트·Unreal이 원인을 구분한다.
			database = "DOWN";
		}
		return Map.of("status", "UP", "service", "cello-mes-backend", "database", database);
	}
}
