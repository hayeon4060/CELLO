package com.varion.cello.mes.master;

import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

import org.springframework.stereotype.Service;

import com.varion.cello.mes.common.ApiException;

@Service
public class MasterCatalog {

	public static final List<String> FLOW = List.of("TR", "CM", "FX", "FN", "IN");
	public static final List<String> OPTIONS = List.of("ADAS", "SUNROOF", "SEAT");
	private static final Set<String> POWERTRAINS = Set.of("HEV", "EV");
	private static final Set<String> OBJECTIVES = Set.of("MAKESPAN", "SLACK", "SETUP", "BALANCE");
	private static final ZoneOffset KST = ZoneOffset.ofHours(9);

	public record Model(String model, String name, String powertrain, List<String> processFlow,
			List<String> options) {}
	public record BaseTime(String model, String cellType, int sec) {}
	public record OptionAdd(String option, String cellType, String model, int sec) {}
	public record StdTimes(List<BaseTime> base, List<OptionAdd> optionAdd) {}
	public record Setup(int samePowertrainSec, int diffPowertrainSec) {}
	public record CellType(String cellType, String name, int count, int column, int defaultBuffer, Setup setup) {}
	public record Shift(String start, String end) {}
	public record ScoreWeights(double balanceBeta, double setupWeight) {}
	public record Operation(int agvCount, double agvSpeedMps, List<Shift> shifts,
			int workTimeVariationPct, long seed, int bufferSize, String selectDeadline,
			String defaultObjective, ScoreWeights scoreWeights) {}
	public record Version(long masterVersion, OffsetDateTime savedAt, String savedBy) {}
	public record Impact(int calculations, int deployments) {}
	public record Preview(Impact affected, Object before, Object after) {}
	public record SaveResult(long masterVersion, OffsetDateTime savedAt, Impact affected) {}

	private final Map<String, Model> models = new LinkedHashMap<>();
	private StdTimes stdTimes;
	private List<CellType> cellTypes;
	private Operation operation;
	private long masterVersion = 1;
	private OffsetDateTime savedAt = OffsetDateTime.now(KST);
	private String savedBy = "SYSTEM";

	public MasterCatalog() {
		String[] codes = {"A", "B", "C", "D", "E", "F", "G", "H"};
		String[] names = {"중형 SUV", "중형 전기 SUV", "소형 EV", "준중형 세단",
				"중형 SUV 7인승", "고성능 전기 SUV", "소형 하이브리드 SUV", "준중형 전기 세단"};
		String[] powertrains = {"HEV", "EV", "EV", "HEV", "HEV", "EV", "HEV", "EV"};
		int[][] minutes = {
				{30, 28, 15, 24, 18}, {32, 32, 16, 22, 18},
				{26, 26, 14, 20, 16}, {33, 29, 17, 26, 19},
				{34, 30, 16, 28, 18}, {34, 36, 18, 24, 20},
				{27, 25, 13, 21, 17}, {35, 31, 20, 25, 20}
		};
		List<BaseTime> base = new ArrayList<>();
		for (int i = 0; i < codes.length; i++) {
			models.put(codes[i], new Model(codes[i], names[i], powertrains[i], FLOW, OPTIONS));
			for (int j = 0; j < FLOW.size(); j++) {
				base.add(new BaseTime(codes[i], FLOW.get(j), minutes[i][j] * 60));
			}
		}
		stdTimes = new StdTimes(List.copyOf(base), List.of(
				new OptionAdd("ADAS", "FX", null, 600),
				new OptionAdd("ADAS", "IN", null, 240),
				new OptionAdd("SUNROOF", "TR", null, 360),
				new OptionAdd("SEAT", "FN", null, 240)));
		cellTypes = List.of(
				new CellType("TR", "트림", 3, 1, 3, new Setup(0, 0)),
				new CellType("CM", "샤시 메리지", 2, 2, 3, new Setup(300, 600)),
				new CellType("FX", "유연", 3, 3, 3, new Setup(360, 360)),
				new CellType("FN", "파이널", 2, 4, 3, new Setup(0, 0)),
				new CellType("IN", "검차", 2, 5, 3, new Setup(0, 0)));
		operation = new Operation(12, 0.4, List.of(new Shift("06:00", "14:00"),
				new Shift("14:00", "22:00")), 0, 42, 3, "05:50", "MAKESPAN",
				new ScoreWeights(1.0, 1000));
	}

	public synchronized List<Model> models() {
		return List.copyOf(models.values());
	}

	public synchronized Model model(String code) {
		Model found = models.get(code);
		if (found == null) throw ApiException.notFound("MODEL", code);
		return found;
	}

	public List<String> options() {
		return OPTIONS;
	}

	public synchronized StdTimes stdTimes() {
		return stdTimes;
	}

	public synchronized List<CellType> cellTypes() {
		return cellTypes;
	}

	public synchronized Operation operation() {
		return operation;
	}

	public synchronized Version version() {
		return new Version(masterVersion, savedAt, savedBy);
	}

	public synchronized Object createModel(Model value, boolean dryRun, String user) {
		validateModel(value);
		if (models.containsKey(value.model())) throw ApiException.invalidState("이미 있는 차종: " + value.model());
		if (dryRun) return preview(null, value);
		models.put(value.model(), copy(value));
		return save(user);
	}

	public synchronized Object updateModel(String code, Model value, boolean dryRun, String user) {
		Model before = model(code);
		validateModel(value);
		if (!code.equals(value.model())) throw new IllegalArgumentException("경로와 차종 코드가 다릅니다");
		if (dryRun) return preview(before, value);
		models.put(code, copy(value));
		return save(user);
	}

	public synchronized Object updateStdTimes(StdTimes value, boolean dryRun, String user) {
		validateStdTimes(value);
		if (dryRun) return preview(stdTimes, value);
		stdTimes = new StdTimes(List.copyOf(value.base()), List.copyOf(value.optionAdd()));
		return save(user);
	}

	public synchronized Object updateCellTypes(List<CellType> value, boolean dryRun, String user) {
		validateCellTypes(value);
		if (dryRun) return preview(cellTypes, value);
		cellTypes = List.copyOf(value);
		return save(user);
	}

	public synchronized Object updateOperation(Operation value, boolean dryRun, String user) {
		validateOperation(value);
		if (dryRun) return preview(operation, value);
		operation = value;
		return save(user);
	}

	public synchronized int standardSeconds(String model, List<String> options, String cellType) {
		this.model(model);
		if (options == null) throw new IllegalArgumentException("options는 필수입니다");
		BaseTime base = stdTimes.base().stream()
				.filter(x -> x.model().equals(model) && x.cellType().equals(cellType))
				.findFirst().orElseThrow(() -> new IllegalArgumentException("표준시간 없음: " + model + "/" + cellType));
		int sec = base.sec();
		for (String option : options) {
			if (!OPTIONS.contains(option)) throw new IllegalArgumentException("알 수 없는 옵션: " + option);
			OptionAdd add = stdTimes.optionAdd().stream()
					.filter(x -> x.option().equals(option) && x.cellType().equals(cellType)
							&& model.equals(x.model())).findFirst()
					.orElseGet(() -> stdTimes.optionAdd().stream()
							.filter(x -> x.option().equals(option) && x.cellType().equals(cellType) && x.model() == null)
							.findFirst().orElse(null));
			if (add != null) sec += add.sec();
		}
		if (sec <= 0) throw new IllegalArgumentException("계산된 표준시간은 양수여야 합니다");
		return sec;
	}

	private Preview preview(Object before, Object after) {
		return new Preview(new Impact(0, 0), before, after);
	}

	private SaveResult save(String user) {
		String actor = user == null || user.isBlank() ? "UNKNOWN" : user;
		try {
			actor = URLDecoder.decode(actor, StandardCharsets.UTF_8);
		} catch (IllegalArgumentException ignored) {
			// 잘못 인코딩된 이름도 저장 흐름을 중단시키지 않는다.
		}
		actor = actor.replaceAll("[\\p{Cntrl}]", "").trim();
		if (actor.isEmpty()) actor = "UNKNOWN";
		masterVersion++;
		savedAt = OffsetDateTime.now(KST);
		savedBy = actor;
		return new SaveResult(masterVersion, savedAt, new Impact(0, 0));
	}

	private Model copy(Model value) {
		return new Model(value.model(), value.name(), value.powertrain(),
				List.copyOf(value.processFlow()), List.copyOf(value.options() == null ? OPTIONS : value.options()));
	}

	private void validateModel(Model value) {
		if (value == null) throw new IllegalArgumentException("차종은 필수입니다");
		if (value.model() == null || !value.model().matches("[A-Z][A-Z0-9]{0,9}")) {
			throw new IllegalArgumentException("차종 코드는 대문자와 숫자여야 합니다");
		}
		if (value.name() == null || value.name().isBlank()) throw new IllegalArgumentException("차종 이름은 필수입니다");
		if (!POWERTRAINS.contains(value.powertrain())) throw new IllegalArgumentException("파워트레인은 EV 또는 HEV입니다");
		if (value.processFlow() == null || !value.processFlow().equals(FLOW)) {
			throw new IllegalArgumentException("1차 공정 경로는 TR, CM, FX, FN, IN입니다");
		}
		if (value.options() != null && !OPTIONS.containsAll(value.options())) {
			throw new IllegalArgumentException("알 수 없는 옵션이 있습니다");
		}
	}

	private void validateStdTimes(StdTimes value) {
		if (value == null || value.base() == null || value.optionAdd() == null) {
			throw new IllegalArgumentException("base와 optionAdd는 필수입니다");
		}
		Set<String> baseKeys = new HashSet<>();
		for (BaseTime row : value.base()) {
			if (row == null || !models.containsKey(row.model()) || !FLOW.contains(row.cellType()) || row.sec() <= 0) {
				throw new IllegalArgumentException("유효하지 않은 기본 표준시간입니다");
			}
			if (!baseKeys.add(row.model() + "/" + row.cellType())) throw new IllegalArgumentException("기본 표준시간 중복");
		}
		for (String model : models.keySet()) {
			for (String type : FLOW) {
				if (!baseKeys.contains(model + "/" + type)) throw new IllegalArgumentException("표준시간 누락: " + model + "/" + type);
			}
		}
		Set<String> optionKeys = new HashSet<>();
		for (OptionAdd row : value.optionAdd()) {
			if (row == null || !OPTIONS.contains(row.option()) || !FLOW.contains(row.cellType())
					|| row.model() != null && !models.containsKey(row.model())) {
				throw new IllegalArgumentException("유효하지 않은 옵션 가산시간입니다");
			}
			String key = row.option() + "/" + row.cellType() + "/" + row.model();
			if (!optionKeys.add(key)) throw new IllegalArgumentException("옵션 가산시간 중복");
		}
		for (String model : models.keySet()) {
			for (String type : FLOW) {
				int base = value.base().stream().filter(x -> x.model().equals(model) && x.cellType().equals(type))
						.findFirst().orElseThrow().sec();
				for (String option : OPTIONS) {
					int add = value.optionAdd().stream().filter(x -> x.option().equals(option) && x.cellType().equals(type)
							&& model.equals(x.model())).findFirst()
							.orElseGet(() -> value.optionAdd().stream().filter(x -> x.option().equals(option)
									&& x.cellType().equals(type) && x.model() == null).findFirst().orElse(new OptionAdd(option, type, null, 0))).sec();
					if (base + add <= 0) throw new IllegalArgumentException("옵션 적용 후 표준시간이 0 이하입니다");
				}
			}
		}
	}

	private void validateCellTypes(List<CellType> value) {
		if (value == null || value.size() != FLOW.size()) throw new IllegalArgumentException("셀 종류 5개가 필요합니다");
		Set<String> seen = new HashSet<>();
		for (CellType row : value) {
			if (row == null || !FLOW.contains(row.cellType()) || !seen.add(row.cellType())
					|| row.name() == null || row.name().isBlank() || row.setup() == null
					|| row.setup().samePowertrainSec() < 0 || row.setup().diffPowertrainSec() < 0
					|| row.defaultBuffer() != 3) {
				throw new IllegalArgumentException("유효하지 않은 셀 종류입니다");
			}
			CellType current = cellTypes.stream().filter(x -> x.cellType().equals(row.cellType())).findFirst().orElseThrow();
			if (row.count() != current.count() || row.column() != current.column()) {
				throw new IllegalArgumentException("셀 개수·열은 레이아웃과 함께 변경해야 합니다");
			}
		}
	}

	private void validateOperation(Operation value) {
		if (value == null || value.agvCount() < 1 || !Double.isFinite(value.agvSpeedMps())
					|| value.agvSpeedMps() <= 0 || value.bufferSize() != 3
					|| value.workTimeVariationPct() != 0 || value.shifts() == null
					|| !value.shifts().equals(List.of(new Shift("06:00", "14:00"), new Shift("14:00", "22:00")))
					|| value.selectDeadline() == null || !value.selectDeadline().matches("([01]\\d|2[0-3]):[0-5]\\d")
					|| !OBJECTIVES.contains(value.defaultObjective()) || value.scoreWeights() == null
					|| !Double.isFinite(value.scoreWeights().balanceBeta()) || value.scoreWeights().balanceBeta() < 0
					|| !Double.isFinite(value.scoreWeights().setupWeight()) || value.scoreWeights().setupWeight() < 0) {
			throw new IllegalArgumentException("유효하지 않은 운영 설정입니다");
		}
	}
}
