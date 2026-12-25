package com.varion.cello.mes.schedule;

import java.util.List;
import java.util.Set;

import org.springframework.http.HttpStatus;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

import com.varion.cello.mes.common.ApiException;

import tools.jackson.databind.ObjectMapper;

@Service
public class ScheduleRulesService {
	private static final Set<String> OBJECTIVES = Set.of("MAKESPAN", "SLACK", "SETUP", "BALANCE");

	public record Limits(String latestCompleteAt, Integer minSlackMin, Integer maxSetupCount,
			Integer maxCellUtilSpreadPct) {}
	public record Rules(List<String> objectives, Limits limits, String ruleVersion) {}

	private final JdbcTemplate jdbc;
	private final ObjectMapper mapper;

	public ScheduleRulesService(JdbcTemplate jdbc, ObjectMapper mapper) {
		this.jdbc = jdbc;
		this.mapper = mapper;
	}

	public Rules get() {
		List<String> values = jdbc.queryForList("SELECT value_json FROM schedule_rules WHERE id = 1", String.class);
		if (values.isEmpty()) {
			throw new ApiException(HttpStatus.NOT_FOUND, "SCHEDULE_RULES_NOT_FOUND", "저장된 스케줄 조건이 없어요");
		}
		return mapper.readValue(values.getFirst(), Rules.class);
	}

	@Transactional
	public synchronized Rules put(Rules rules) {
		validate(rules);
		String json = mapper.writeValueAsString(rules);
		int updated = jdbc.update("UPDATE schedule_rules SET value_json = ?, updated_at = CURRENT_TIMESTAMP WHERE id = 1", json);
		if (updated == 0) {
			jdbc.update("INSERT INTO schedule_rules(id, value_json, updated_at) VALUES (1, ?, CURRENT_TIMESTAMP)", json);
		}
		return rules;
	}

	@Transactional
	public synchronized void delete() {
		jdbc.update("DELETE FROM schedule_rules WHERE id = 1");
	}

	private static void validate(Rules rules) {
		if (rules == null || rules.objectives() == null || rules.objectives().isEmpty()
				|| rules.objectives().stream().anyMatch(x -> x == null || !OBJECTIVES.contains(x))
				|| rules.objectives().stream().distinct().count() != rules.objectives().size()) {
			throw new IllegalArgumentException("objectives에는 중복 없이 목적을 하나 이상 골라 주세요");
		}
		Limits limits = rules.limits();
		if (limits == null // 안의 값이 null이면 목표 없음
				|| limits.latestCompleteAt() != null && !limits.latestCompleteAt().matches("([01]\\d|2[0-3]):[0-5]\\d")
				|| limits.minSlackMin() != null && limits.minSlackMin() < 0
				|| limits.maxSetupCount() != null && limits.maxSetupCount() < 0
				|| limits.maxCellUtilSpreadPct() != null && (limits.maxCellUtilSpreadPct() < 0 || limits.maxCellUtilSpreadPct() > 100)) {
			throw new IllegalArgumentException("limits의 시각과 목표값을 올바르게 넣어 주세요");
		}
		if (rules.ruleVersion() == null || rules.ruleVersion().isBlank()) {
			throw new IllegalArgumentException("ruleVersion은 필수입니다");
		}
	}
}
