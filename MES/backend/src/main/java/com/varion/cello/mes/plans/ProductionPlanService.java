package com.varion.cello.mes.plans;

import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

import com.varion.cello.mes.common.AfterCommitNotifications;
import com.varion.cello.mes.common.ApiException;
import com.varion.cello.mes.master.MasterCatalog;

@Service
public class ProductionPlanService {

	public record Progress(int completed, int total) {}
	public record PlanLine(String lineId, LocalDate planDate, String model, List<String> options,
			int qty, LocalDate dueDate, OffsetDateTime dueAt, String status,
			Progress progress, List<String> vehicles, boolean needsReplan,
			String forecastCompleteAt, String planCompleteAt) {}
	public record Total(int lines, int vehicles, int completed) {}
	public record PlanView(LocalDate planDate, int revision, OffsetDateTime receivedAt,
			List<PlanLine> items, Total total, Object forecast) {}
	public record ImportError(String lineId, String reason) {}
	public record ImportResult(LocalDate planDate, int lines, int vehicles, int revision,
			List<ImportError> errors) {}

	private final ErpPlanSource source;
	private final MasterCatalog master;
	private final AfterCommitNotifications notifications;
	private final ProductionPlanRepository repository;

	public ProductionPlanService(ErpPlanSource source, MasterCatalog master, AfterCommitNotifications notifications,
			ProductionPlanRepository repository) {
		this.source = source;
		this.master = master;
		this.notifications = notifications;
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

	@Transactional
	public ImportResult importPlan(LocalDate date) {
		if (repository.operating(date)) throw ApiException.invalidState("운영 중에는 계획을 다시 받을 수 없어요. 운영이 끝난 뒤 받아 주세요");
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
						new Progress(0, row.qty()), List.copyOf(vehicles), false, null, null));
			} catch (IllegalArgumentException | ApiException e) {
				errors.add(new ImportError(id, e.getMessage()));
			}
		}
		if (valid.isEmpty()) throw new IllegalArgumentException("유효한 생산계획 줄이 없습니다");
		int vehicleCount = valid.stream().mapToInt(PlanLine::qty).sum();
		int revision = repository.nextRevision(date);
		repository.replace(date, revision, OffsetDateTime.now(ZoneOffset.ofHours(9)), List.copyOf(valid));
		notifications.send("/topic/production-plans/" + date,
				Map.of("planDate", date.toString(), "revision", revision, "outdated", revision > 1));
		return new ImportResult(date, valid.size(), vehicleCount, revision, List.copyOf(errors));
	}

	private void validate(ErpPlanSource.SourceLine row, LocalDate date, Set<String> seen) {
		if (row == null || row.lineId() == null || row.lineId().isBlank() || seen.contains(row.lineId())) {
			throw new IllegalArgumentException("계획 줄 번호 누락 또는 중복");
		}
		if (row.qty() < 1 || row.qty() > 999) throw new IllegalArgumentException("수량은 1~999여야 합니다");
		if (row.dueDate() == null || row.dueDate().isBefore(date)) throw new IllegalArgumentException("납기일이 잘못되었습니다");
		// JSON을 읽으면 시각이 UTC로 바뀐다. 한국 날짜로 되돌려 비교하지 않으면 0~9시 납기가 전날로 보인다
		if (row.dueAt() != null && !row.dueAt().withOffsetSameInstant(ZoneOffset.ofHours(9)).toLocalDate().equals(row.dueDate())) {
			throw new IllegalArgumentException("납기 시각의 날짜와 납기일이 다릅니다");
		}
		master.model(row.model());
		if (row.options() == null || !MasterCatalog.OPTIONS.containsAll(row.options())
				|| new HashSet<>(row.options()).size() != row.options().size()) {
			throw new IllegalArgumentException("옵션이 잘못되었습니다");
		}
	}
}
