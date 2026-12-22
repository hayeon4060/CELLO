package com.varion.cello.mes.master;

import java.sql.ResultSet;
import java.sql.SQLException;
import java.time.OffsetDateTime;
import java.util.List;

import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Repository;

import com.varion.cello.mes.common.KstTime;

@Repository
public class MasterRepository {

	private final JdbcTemplate jdbc;

	public MasterRepository(JdbcTemplate jdbc) {
		this.jdbc = jdbc;
	}

	public List<MasterCatalog.Model> models() {
		return jdbc.query("SELECT model, name, powertrain FROM vehicle_model ORDER BY model",
				(rs, row) -> model(rs));
	}

	public MasterCatalog.Model model(String code) {
		List<MasterCatalog.Model> rows = jdbc.query(
				"SELECT model, name, powertrain FROM vehicle_model WHERE model = ?",
				(rs, row) -> model(rs), code);
		return rows.isEmpty() ? null : rows.getFirst();
	}

	private MasterCatalog.Model model(ResultSet rs) throws SQLException {
		String code = rs.getString("model");
		List<String> flow = jdbc.queryForList(
				"SELECT cell_type FROM model_process_flow WHERE model = ? ORDER BY position", String.class, code);
		List<String> options = jdbc.queryForList(
				"SELECT option_code FROM model_option WHERE model = ? ORDER BY option_code", String.class, code);
		return new MasterCatalog.Model(code, rs.getString("name"), rs.getString("powertrain"), flow, options);
	}

	public MasterCatalog.StdTimes stdTimes() {
		List<MasterCatalog.BaseTime> base = jdbc.query(
				"SELECT model, cell_type, seconds FROM standard_base_time ORDER BY model, cell_type",
				(rs, row) -> new MasterCatalog.BaseTime(rs.getString(1), rs.getString(2), rs.getInt(3)));
		List<MasterCatalog.OptionAdd> optionAdd = jdbc.query(
				"SELECT option_code, cell_type, model, seconds FROM standard_option_time ORDER BY option_code, cell_type, model",
				(rs, row) -> new MasterCatalog.OptionAdd(rs.getString(1), rs.getString(2),
						"*".equals(rs.getString(3)) ? null : rs.getString(3), rs.getInt(4)));
		return new MasterCatalog.StdTimes(base, optionAdd);
	}

	public List<MasterCatalog.CellType> cellTypes() {
		return jdbc.query("SELECT cell_type, name, cell_count, column_no, default_buffer, "
				+ "same_powertrain_seconds, diff_powertrain_seconds FROM cell_type_config ORDER BY column_no",
				(rs, row) -> new MasterCatalog.CellType(rs.getString(1), rs.getString(2), rs.getInt(3),
						rs.getInt(4), rs.getInt(5), new MasterCatalog.Setup(rs.getInt(6), rs.getInt(7))));
	}

	public MasterCatalog.Operation operation() {
		List<MasterCatalog.Shift> shifts = jdbc.query(
				"SELECT start_time, end_time FROM operation_shift ORDER BY position",
				(rs, row) -> new MasterCatalog.Shift(rs.getString(1), rs.getString(2)));
		return jdbc.queryForObject("SELECT agv_count, agv_speed_mps, work_time_variation_pct, random_seed, "
				+ "buffer_size, select_deadline, default_objective, balance_beta, setup_weight "
				+ "FROM operation_config WHERE singleton_id = 1",
				(rs, row) -> new MasterCatalog.Operation(rs.getInt(1), rs.getDouble(2), shifts, rs.getInt(3),
						rs.getLong(4), rs.getInt(5), rs.getString(6), rs.getString(7),
						new MasterCatalog.ScoreWeights(rs.getDouble(8), rs.getDouble(9))));
	}

	public MasterCatalog.Version version() {
		return jdbc.queryForObject("SELECT master_version, saved_at, saved_by FROM master_version WHERE singleton_id = 1",
				(rs, row) -> new MasterCatalog.Version(rs.getLong(1), KstTime.read(rs, "saved_at"), rs.getString(3)));
	}

	public void insertModel(MasterCatalog.Model value) {
		jdbc.update("INSERT INTO vehicle_model(model, name, powertrain) VALUES (?, ?, ?)",
				value.model(), value.name(), value.powertrain());
		insertModelChildren(value);
	}

	public void updateModel(MasterCatalog.Model value) {
		jdbc.update("UPDATE vehicle_model SET name = ?, powertrain = ? WHERE model = ?",
				value.name(), value.powertrain(), value.model());
		jdbc.update("DELETE FROM model_process_flow WHERE model = ?", value.model());
		jdbc.update("DELETE FROM model_option WHERE model = ?", value.model());
		insertModelChildren(value);
	}

	private void insertModelChildren(MasterCatalog.Model value) {
		for (int i = 0; i < value.processFlow().size(); i++) {
			jdbc.update("INSERT INTO model_process_flow(model, position, cell_type) VALUES (?, ?, ?)",
					value.model(), i + 1, value.processFlow().get(i));
		}
		for (String option : value.options()) {
			jdbc.update("INSERT INTO model_option(model, option_code) VALUES (?, ?)", value.model(), option);
		}
	}

	public void replaceStdTimes(MasterCatalog.StdTimes value) {
		jdbc.update("DELETE FROM standard_option_time");
		jdbc.update("DELETE FROM standard_base_time");
		for (MasterCatalog.BaseTime row : value.base()) {
			jdbc.update("INSERT INTO standard_base_time(model, cell_type, seconds) VALUES (?, ?, ?)",
					row.model(), row.cellType(), row.sec());
		}
		for (MasterCatalog.OptionAdd row : value.optionAdd()) {
			jdbc.update("INSERT INTO standard_option_time(option_code, cell_type, model, seconds) VALUES (?, ?, ?, ?)",
					row.option(), row.cellType(), row.model() == null ? "*" : row.model(), row.sec());
		}
	}

	public void replaceCellTypes(List<MasterCatalog.CellType> value) {
		for (MasterCatalog.CellType row : value) {
			jdbc.update("UPDATE cell_type_config SET name = ?, cell_count = ?, column_no = ?, default_buffer = ?, "
					+ "same_powertrain_seconds = ?, diff_powertrain_seconds = ? WHERE cell_type = ?",
					row.name(), row.count(), row.column(), row.defaultBuffer(), row.setup().samePowertrainSec(),
					row.setup().diffPowertrainSec(), row.cellType());
		}
	}

	public void updateOperation(MasterCatalog.Operation value) {
		jdbc.update("UPDATE operation_config SET agv_count = ?, agv_speed_mps = ?, work_time_variation_pct = ?, "
				+ "random_seed = ?, buffer_size = ?, select_deadline = ?, default_objective = ?, balance_beta = ?, "
				+ "setup_weight = ? WHERE singleton_id = 1", value.agvCount(), value.agvSpeedMps(),
				value.workTimeVariationPct(), value.seed(), value.bufferSize(), value.selectDeadline(),
				value.defaultObjective(), value.scoreWeights().balanceBeta(), value.scoreWeights().setupWeight());
		jdbc.update("DELETE FROM operation_shift");
		for (int i = 0; i < value.shifts().size(); i++) {
			MasterCatalog.Shift shift = value.shifts().get(i);
			jdbc.update("INSERT INTO operation_shift(position, start_time, end_time) VALUES (?, ?, ?)",
					i + 1, shift.start(), shift.end());
		}
	}

	public MasterCatalog.Version bumpVersion(String actor, OffsetDateTime savedAt) {
		jdbc.update("UPDATE master_version SET master_version = master_version + 1, saved_at = ?, saved_by = ? "
				+ "WHERE singleton_id = 1", savedAt, actor);
		return version();
	}
}
