package com.varion.cello.mes.estimate.model;

import java.util.Collection;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;

/**
 * 표준 작업시간 표 — 차종 × 옵션 × 셀 종류 (05 API 명세서 §3.2).
 *
 * <p>차 1대의 셀 종류별 표준시간 = 차종 기본 시간 + 그 차 옵션들의 추가 시간 합.
 * 같은 옵션·셀 종류에 "모든 차종용"과 "특정 차종용" 추가 시간이 둘 다 있으면 특정 차종용을 쓴다.
 */
public final class StdTimeTable {

	/** 차종 기본 시간. */
	public record Base(String model, String cellType, int sec) {
	}

	/** 옵션 추가 시간. model이 null이면 모든 차종에 적용. 음수도 허용. */
	public record OptionAdd(String option, String cellType, String model, int sec) {
	}

	private final Map<String, Map<String, Integer>> baseByModel = new HashMap<>();
	// option -> cellType -> (model or "*") -> sec
	private final Map<String, Map<String, Map<String, Integer>>> optionAdds = new HashMap<>();

	private static final String ANY_MODEL = "*";

	public StdTimeTable(Collection<Base> base, Collection<OptionAdd> optionAdd) {
		for (Base b : base) {
			if (b.sec() < 0) {
				throw new IllegalArgumentException("기본 시간은 0 이상: " + b);
			}
			Integer prev = baseByModel.computeIfAbsent(b.model(), k -> new HashMap<>()).put(b.cellType(), b.sec());
			if (prev != null) {
				throw new IllegalArgumentException("기본 시간 중복: " + b.model() + "/" + b.cellType());
			}
		}
		for (OptionAdd a : optionAdd) {
			String key = a.model() == null ? ANY_MODEL : a.model();
			Integer prev = optionAdds.computeIfAbsent(a.option(), k -> new HashMap<>())
				.computeIfAbsent(a.cellType(), k -> new HashMap<>())
				.put(key, a.sec());
			if (prev != null) {
				throw new IllegalArgumentException("옵션 추가 시간 중복: " + a);
			}
		}
	}

	/**
	 * 차 1대의 셀 종류별 표준시간을 계산한다.
	 *
	 * @param model 차종
	 * @param processFlow 그 차종의 공정 순서 (결과 맵의 키 순서가 된다)
	 * @param options 차에 붙은 옵션
	 * @return 셀 종류 → 표준시간(초), 공정 순서대로
	 */
	public Map<String, Integer> stdSecFor(String model, List<String> processFlow, Collection<String> options) {
		Map<String, Integer> base = baseByModel.get(model);
		if (base == null) {
			throw new IllegalArgumentException("기본 시간이 없는 차종: " + model);
		}
		Map<String, Integer> result = new LinkedHashMap<>();
		for (String cellType : processFlow) {
			Integer sec = base.get(cellType);
			if (sec == null) {
				throw new IllegalArgumentException("기본 시간 없음: " + model + "/" + cellType);
			}
			int total = sec;
			for (String option : options) {
				total += optionAddSec(option, cellType, model);
			}
			if (total < 0) {
				throw new IllegalArgumentException("표준시간이 음수: " + model + "/" + cellType + " " + options);
			}
			result.put(cellType, total);
		}
		return result;
	}

	private int optionAddSec(String option, String cellType, String model) {
		Map<String, Integer> byModel = optionAdds.getOrDefault(option, Map.of()).get(cellType);
		if (byModel == null) {
			return 0;
		}
		Integer specific = byModel.get(model);
		if (specific != null) {
			return specific;
		}
		return byModel.getOrDefault(ANY_MODEL, 0);
	}

	public boolean hasModel(String model) {
		return baseByModel.containsKey(model);
	}

	public static StdTimeTable of(Collection<Base> base, Collection<OptionAdd> optionAdd) {
		return new StdTimeTable(Objects.requireNonNull(base), Objects.requireNonNull(optionAdd));
	}
}
