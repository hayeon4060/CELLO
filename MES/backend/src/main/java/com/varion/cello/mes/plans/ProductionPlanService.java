package com.varion.cello.mes.plans;

import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

import org.springframework.messaging.simp.SimpMessagingTemplate;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.master.MasterCatalog;

@Service
public class ProductionPlanService {

	public record Progress(int completed, int total) {}
	public record PlanLine(String lineId, LocalDate planDate, String model, List<String> options,
			int qty, LocalDate dueDate, OffsetDateTime dueAt, String status,
			Progress progress, List<String> vehicles, boolean needsReplan) {}
	public record Total(int lines, int vehicles, int completed) {}
	public record PlanView(LocalDate planDate, int revision, OffsetDateTime receivedAt,
			List<PlanLine> items, Total total, Object forecast) {}
	public record ImportError(String lineId, String reason) {}
	public record ImportResult(LocalDate planDate, int lines, int vehicles, int revision,
			List<ImportError> errors) {}

	private final ErpPlanSource source;
	private final MasterCatalog master;
	private final SimpMessagingTemplate messaging;
	private final ProductionPlanRepository repository;

	public ProductionPlanService(ErpPlanSource source, MasterCatalog master, SimpMessagingTemplate messaging,
			ProductionPlanRepository repository) {
		this.source = source;
		this.master = master;
		this.messaging = messaging;
		this.repository = repository;
	}

	public ErpPlanSource.SourcePlan erpPlan(LocalDate date) {
		return source.load(date);
	}

	public PlanView plan(LocalDate date) {
		PlanView found = repository.find(date);
		if (found == null) throw ApiException.notFound("PLAN", date.toString());
		return found;
	}

	/** 가장 최근에 받은 계획의 생산일. 받은 계획이 없으면 null. */
	public LocalDate latestPlanDate() {
		return repository.latestPlanDate();
	}

	public PlanLine line(LocalDate date, String lineId) {
		return plan(date).items().stream().filter(x -> x.lineId().equals(lineId))
				.findFirst().orElseThrow(() -> ApiException.notFound("PLAN_LINE", lineId));
	}

	@Transactional
	public ImportResult importPlan(LocalDate date) {
		ErpPlanSource.SourcePlan external = source.load(date);
		if (external == null || !date.equals(external.planDate()) || external.lines() == null) {
			throw new IllegalArgumentException("ERP 계획 날짜 또는 줄 목록이 잘못되었습니다");
		}
		List<PlanLine> valid = new ArrayList<>();
		List<ImportError> errors = new ArrayList<>();
		Set<String> seen = new HashSet<>();
		for (ErpPlanSource.SourceLine row : external.lines()) {
			String id = row == null ? null : row.lineId();
			try {
				validate(row, date, seen);
				seen.add(row.lineId());
				List<String> vehicles = new ArrayList<>();
				for (int i = 1; i <= row.qty(); i++) vehicles.add(row.lineId() + "-" + String.format("%02d", i));
				valid.add(new PlanLine(row.lineId(), date, row.model(), List.copyOf(row.options()),
						row.qty(), row.dueDate(), row.dueAt(), "PLANNED",
						new Progress(0, row.qty()), List.copyOf(vehicles), false));
			} catch (IllegalArgumentException | ApiException e) {
				errors.add(new ImportError(id, e.getMessage()));
			}
		}
		if (valid.isEmpty()) throw new IllegalArgumentException("유효한 생산계획 줄이 없습니다");
		int vehicleCount = valid.stream().mapToInt(PlanLine::qty).sum();
		int revision = repository.nextRevision(date);
		repository.replace(date, revision, OffsetDateTime.now(ZoneOffset.ofHours(9)), List.copyOf(valid));
		messaging.convertAndSend("/topic/production-plans/" + date,
				(Object) Map.of("planDate", date.toString(), "revision", revision, "outdated", revision > 1));
		return new ImportResult(date, valid.size(), vehicleCount, revision, List.copyOf(errors));
	}

	private void validate(ErpPlanSource.SourceLine row, LocalDate date, Set<String> seen) {
		if (row == null || row.lineId() == null || row.lineId().isBlank() || seen.contains(row.lineId())) {
			throw new IllegalArgumentException("계획 줄 번호 누락 또는 중복");
		}
		if (row.qty() < 1 || row.qty() > 999) throw new IllegalArgumentException("수량은 1~999여야 합니다");
		if (row.dueDate() == null || row.dueDate().isBefore(date)) throw new IllegalArgumentException("납기일이 잘못되었습니다");
		if (row.dueAt() != null && !row.dueAt().toLocalDate().equals(row.dueDate())) {
			throw new IllegalArgumentException("납기 시각의 날짜와 납기일이 다릅니다");
		}
		master.model(row.model());
		if (row.options() == null || !MasterCatalog.OPTIONS.containsAll(row.options())
				|| new HashSet<>(row.options()).size() != row.options().size()) {
			throw new IllegalArgumentException("옵션이 잘못되었습니다");
		}
	}
}
