package com.varion.cello.mes.estimate.model;

import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Objects;

/**
 * 최적화로 바꿔 보는 값 — 후보 스케줄 하나를 정한다 (docs/01 §4.2).
 *
 * @param releaseOrder 투입 순서 (차량 id). 모든 차가 한 번씩 들어 있어야 한다
 * @param releaseAt 차별 투입 가능 시각(시작부터 초). 비어 있으면 투입 조건이 되는 대로 바로 투입
 * @param cellRules 셀 선택 규칙 우선순위
 * @param agvCount AGV 대수 = 공장 안에 동시에 있을 수 있는 차 대수 상한
 * @param bufferSize 셀 종류별 입구 버퍼(셀 1개당 0~3). 없는 종류는 기본값
 */
public record Levers(List<String> releaseOrder, Map<String, Integer> releaseAt, List<CellRule> cellRules,
		int agvCount, Map<String, Integer> bufferSize) {

	public static final int MAX_BUFFER = 3;

	public static final List<CellRule> DEFAULT_RULES = List.of(CellRule.NO_SETUP, CellRule.SHORTEST_WAIT, CellRule.NEAREST);

	public Levers {
		releaseOrder = List.copyOf(Objects.requireNonNull(releaseOrder, "releaseOrder"));
		releaseAt = releaseAt == null ? Map.of() : Map.copyOf(releaseAt);
		cellRules = cellRules == null || cellRules.isEmpty() ? DEFAULT_RULES : List.copyOf(cellRules);
		bufferSize = bufferSize == null ? Map.of() : Map.copyOf(bufferSize);
		if (agvCount < 1) {
			throw new IllegalArgumentException("AGV 대수는 1 이상: " + agvCount);
		}
		if (new HashSet<>(releaseOrder).size() != releaseOrder.size()) {
			throw new IllegalArgumentException("투입 순서에 같은 차가 두 번 있음");
		}
		if (new HashSet<>(cellRules).size() != cellRules.size()) {
			throw new IllegalArgumentException("셀 선택 규칙이 중복됨: " + cellRules);
		}
		releaseAt.forEach((v, t) -> {
			if (t < 0) {
				throw new IllegalArgumentException("투입 시각은 0 이상: " + v);
			}
		});
		bufferSize.forEach(Levers::checkBuffer);
	}

	static void checkBuffer(String cellType, int size) {
		if (size < 0 || size > MAX_BUFFER) {
			throw new IllegalArgumentException("버퍼 크기는 0~" + MAX_BUFFER + ": " + cellType + "=" + size);
		}
	}

	/** 이 후보에서 쓰는 셀 종류의 버퍼 크기. */
	public int bufferOf(CellType type) {
		return bufferSize.getOrDefault(type.code(), type.defaultBuffer());
	}
}
