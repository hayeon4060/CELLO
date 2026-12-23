package com.varion.cello.mes.master;

import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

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
	/** 한 번에 저장할 것들. 안 바꾼 것은 null. 새 차종은 그 차종까지 넣은 stdTimes와 함께 온다. */
	public record Changes(Model newModel, StdTimes stdTimes, List<CellType> cellTypes, Operation operation) {}
	public record Version(long masterVersion, OffsetDateTime savedAt, String savedBy) {}
	public record Impact(int calculations, int deployments) {}
	public record Preview(Impact affected, Object before, Object after) {}
	public record SaveResult(long masterVersion, OffsetDateTime savedAt, Impact affected) {}

	private final MasterRepository repository;

	public MasterCatalog(MasterRepository repository) {
		this.repository = repository;
	}

	public List<Model> models() {
		return repository.models();
	}

	public Model model(String code) {
		Model found = repository.model(code);
		if (found == null) throw ApiException.notFound("MODEL", code);
		return found;
	}

	public List<String> options() {
		return OPTIONS;
	}

	public StdTimes stdTimes() {
		return repository.stdTimes();
	}

	public List<CellType> cellTypes() {
		return repository.cellTypes();
	}

	public Operation operation() {
		return repository.operation();
	}

	public Version version() {
		return repository.version();
	}

	@Transactional
	public Object createModel(Model value, boolean dryRun, String user) {
		validateModel(value);
		if (repository.model(value.model()) != null) throw ApiException.invalidState("이미 있는 차종: " + value.model());
		if (dryRun) return preview(null, value);
		repository.insertModel(copy(value));
		return save(user);
	}

	@Transactional
	public Object updateModel(String code, Model value, boolean dryRun, String user) {
		Model before = model(code);
		validateModel(value);
		if (!code.equals(value.model())) throw new IllegalArgumentException("경로와 차종 코드가 다릅니다");
		if (dryRun) return preview(before, value);
		repository.updateModel(copy(value));
		return save(user);
	}

	@Transactional
	public Object updateStdTimes(StdTimes value, boolean dryRun, String user) {
		validateStdTimes(value);
		if (dryRun) return preview(stdTimes(), value);
		repository.replaceStdTimes(new StdTimes(List.copyOf(value.base()), List.copyOf(value.optionAdd())));
		return save(user);
	}

	@Transactional
	public Object updateCellTypes(List<CellType> value, boolean dryRun, String user) {
		validateCellTypes(value);
		if (dryRun) return preview(cellTypes(), value);
		repository.replaceCellTypes(List.copyOf(value));
		return save(user);
	}

	@Transactional
	public Object updateOperation(Operation value, boolean dryRun, String user) {
		validateOperation(value);
		if (dryRun) return preview(operation(), value);
		repository.updateOperation(value);
		return save(user);
	}

	/** 여러 항목을 한 트랜잭션으로 저장한다. 하나라도 잘못되면 아무것도 저장하지 않고, 버전은 한 번만 오른다. */
	@Transactional
	public SaveResult updateAll(Changes value, String user) {
		if (value == null || value.newModel() == null && value.stdTimes() == null && value.cellTypes() == null && value.operation() == null) {
			throw new IllegalArgumentException("바뀐 값이 없습니다");
		}
		if (value.newModel() != null) {
			validateModel(value.newModel());
			if (repository.model(value.newModel().model()) != null) throw ApiException.invalidState("이미 있는 차종: " + value.newModel().model());
			repository.insertModel(copy(value.newModel()));
		}
		if (value.stdTimes() != null) {
			validateStdTimes(value.stdTimes());
			repository.replaceStdTimes(value.stdTimes());
		} else if (value.newModel() != null) {
			throw new IllegalArgumentException("새 차종은 표준시간과 함께 저장해야 합니다");
		}
		if (value.cellTypes() != null) {
			validateCellTypes(value.cellTypes());
			repository.replaceCellTypes(value.cellTypes());
		}
		if (value.operation() != null) {
			validateOperation(value.operation());
			repository.updateOperation(value.operation());
		}
		return save(user);
	}

	public int standardSeconds(String model, List<String> options, String cellType) {
		this.model(model);
		if (options == null) throw new IllegalArgumentException("options는 필수입니다");
		StdTimes stdTimes = stdTimes();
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
		Version version = repository.bumpVersion(actor, OffsetDateTime.now(KST));
		return new SaveResult(version.masterVersion(), version.savedAt(), new Impact(0, 0));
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
			if (row == null || repository.model(row.model()) == null || !FLOW.contains(row.cellType()) || row.sec() <= 0) {
				throw new IllegalArgumentException("유효하지 않은 기본 표준시간입니다");
			}
			if (!baseKeys.add(row.model() + "/" + row.cellType())) throw new IllegalArgumentException("기본 표준시간 중복");
		}
		for (String model : repository.models().stream().map(Model::model).toList()) {
			for (String type : FLOW) {
				if (!baseKeys.contains(model + "/" + type)) throw new IllegalArgumentException("표준시간 누락: " + model + "/" + type);
			}
		}
		Set<String> optionKeys = new HashSet<>();
		for (OptionAdd row : value.optionAdd()) {
			if (row == null || !OPTIONS.contains(row.option()) || !FLOW.contains(row.cellType())
					|| row.model() != null && repository.model(row.model()) == null) {
				throw new IllegalArgumentException("유효하지 않은 옵션 가산시간입니다");
			}
			String key = row.option() + "/" + row.cellType() + "/" + row.model();
			if (!optionKeys.add(key)) throw new IllegalArgumentException("옵션 가산시간 중복");
		}
		for (String model : repository.models().stream().map(Model::model).toList()) {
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
			CellType current = cellTypes().stream().filter(x -> x.cellType().equals(row.cellType())).findFirst().orElseThrow();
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
