package com.varion.cello.mes.plans;

import java.sql.Date;
import java.sql.ResultSet;
import java.sql.SQLException;
import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.util.List;

import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Repository;

import com.varion.cello.mes.common.KstTime;

@Repository
public class ProductionPlanRepository {

	private final JdbcTemplate jdbc;

	public ProductionPlanRepository(JdbcTemplate jdbc) {
		this.jdbc = jdbc;
	}

	public ProductionPlanService.PlanView find(LocalDate date) {
		List<ProductionPlanService.PlanView> rows = jdbc.query(
				"SELECT plan_date, revision, received_at FROM production_plan WHERE plan_date = ?",
				(rs, row) -> view(rs), Date.valueOf(date));
		return rows.isEmpty() ? null : rows.getFirst();
	}

	private ProductionPlanService.PlanView view(ResultSet rs) throws SQLException {
		LocalDate date = rs.getObject("plan_date", LocalDate.class);
		List<ProductionPlanService.PlanLine> items = jdbc.query(
				"SELECT line_id, model, qty, due_date, due_at, status, completed, needs_replan "
				+ "FROM production_plan_line WHERE plan_date = ? ORDER BY line_id",
				(rs2, row) -> line(date, rs2), Date.valueOf(date));
		int vehicles = items.stream().mapToInt(ProductionPlanService.PlanLine::qty).sum();
		int completed = items.stream().mapToInt(x -> x.progress().completed()).sum();
		return new ProductionPlanService.PlanView(date, rs.getInt("revision"),
				KstTime.read(rs, "received_at"), items,
				new ProductionPlanService.Total(items.size(), vehicles, completed), null);
	}

	private ProductionPlanService.PlanLine line(LocalDate date, ResultSet rs) throws SQLException {
		String lineId = rs.getString("line_id");
		List<String> options = jdbc.queryForList("SELECT option_code FROM production_plan_line_option "
				+ "WHERE plan_date = ? AND line_id = ? ORDER BY position", String.class, Date.valueOf(date), lineId);
		List<String> vehicles = jdbc.queryForList("SELECT vehicle_id FROM production_vehicle "
				+ "WHERE plan_date = ? AND line_id = ? ORDER BY position", String.class, Date.valueOf(date), lineId);
		int qty = rs.getInt("qty");
		int completed = rs.getInt("completed");
		return new ProductionPlanService.PlanLine(lineId, date, rs.getString("model"), options, qty,
				rs.getObject("due_date", LocalDate.class), KstTime.read(rs, "due_at"),
				rs.getString("status"), new ProductionPlanService.Progress(completed, qty), vehicles,
				rs.getBoolean("needs_replan"), null, null);
	}

	public LocalDate latestPlanDate() {
		List<LocalDate> rows = jdbc.query("SELECT MAX(plan_date) FROM production_plan",
				(rs, row) -> rs.getObject(1, LocalDate.class));
		return rows.isEmpty() ? null : rows.getFirst();
	}

	/** 이 생산일의 계획으로 운영 중인지. 그때 계획을 갈아 끼우면 진행 대수가 0으로 돌아간다. */
	public boolean operating(LocalDate date) {
		return jdbc.queryForObject("SELECT COUNT(*) FROM sim_run WHERE plan_date = ? AND kind = 'OPERATION' "
				+ "AND status IN ('READY','RUNNING','PAUSED')", Integer.class, Date.valueOf(date)) > 0;
	}

	public int nextRevision(LocalDate date) {
		Integer current = jdbc.queryForObject("SELECT COALESCE(MAX(revision), 0) FROM production_plan WHERE plan_date = ?",
				Integer.class, Date.valueOf(date));
		return current == null ? 1 : current + 1;
	}

	public void replace(LocalDate date, int revision, OffsetDateTime receivedAt,
			List<ProductionPlanService.PlanLine> lines) {
		jdbc.update("DELETE FROM production_plan WHERE plan_date = ?", Date.valueOf(date));
		jdbc.update("INSERT INTO production_plan(plan_date, revision, received_at) VALUES (?, ?, ?)",
				Date.valueOf(date), revision, receivedAt);
		for (ProductionPlanService.PlanLine line : lines) {
			jdbc.update("INSERT INTO production_plan_line(plan_date, line_id, model, qty, due_date, due_at, status, "
					+ "completed, needs_replan) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)", Date.valueOf(date),
					line.lineId(), line.model(), line.qty(), Date.valueOf(line.dueDate()), line.dueAt(), line.status(),
					line.progress().completed(), line.needsReplan());
			for (int i = 0; i < line.options().size(); i++) {
				jdbc.update("INSERT INTO production_plan_line_option(plan_date, line_id, position, option_code) "
						+ "VALUES (?, ?, ?, ?)", Date.valueOf(date), line.lineId(), i + 1, line.options().get(i));
			}
			for (int i = 0; i < line.vehicles().size(); i++) {
				jdbc.update("INSERT INTO production_vehicle(plan_date, line_id, position, vehicle_id) VALUES (?, ?, ?, ?)",
						Date.valueOf(date), line.lineId(), i + 1, line.vehicles().get(i));
			}
		}
	}
}
