package com.varion.cello.mes.plans;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.util.List;

import org.springframework.beans.factory.annotation.Value;
import org.springframework.core.io.ClassPathResource;
import org.springframework.stereotype.Component;

import com.varion.cello.mes.common.ApiException;

import tools.jackson.databind.ObjectMapper;

@Component
public class ErpPlanSource {

	public record SourcePlan(LocalDate planDate, List<SourceLine> lines) {}

	public record SourceLine(String lineId, String model, List<String> options, int qty,
			LocalDate dueDate, OffsetDateTime dueAt) {}

	private final ObjectMapper mapper;
	private final Path sampleDir;

	public ErpPlanSource(ObjectMapper mapper, @Value("${cello.erp.sample-dir:erp-sample}") String sampleDir) {
		this.mapper = mapper;
		this.sampleDir = Path.of(sampleDir);
	}

	public SourcePlan load(LocalDate date) {
		String name = "production-plan-" + date + ".json";
		Path file = sampleDir.resolve(name);
		try {
			if (Files.isRegularFile(file)) {
				try (InputStream input = Files.newInputStream(file)) {
					return checked(date, mapper.readValue(input, SourcePlan.class));
				}
			}
			ClassPathResource resource = new ClassPathResource("erp-sample/" + name);
			if (resource.exists()) {
				try (InputStream input = resource.getInputStream()) {
					return checked(date, mapper.readValue(input, SourcePlan.class));
				}
			}
		} catch (IOException e) {
			throw new IllegalStateException("ERP 생산계획 JSON을 읽을 수 없습니다: " + name, e);
		}
		throw ApiException.notFound("ERP_PLAN", date.toString());
	}

	private SourcePlan checked(LocalDate requested, SourcePlan plan) {
		if (plan == null || !requested.equals(plan.planDate()) || plan.lines() == null) {
			throw new IllegalArgumentException("ERP 계획 파일의 날짜 또는 줄 목록이 잘못되었습니다: " + requested);
		}
		return plan;
	}
}
