package com.varion.cello.mes.estimate.model;

import com.fasterxml.jackson.annotation.JsonCreator;
import com.fasterxml.jackson.annotation.JsonValue;

/** 셀 선택 규칙 (docs/06 §3.4 cellRules). 앞 규칙이 같으면 다음 규칙, 그래도 같으면 셀 id 순. */
public enum CellRule {
	/** 셋업 없는 셀. 처음 쓰는 셀도 셋업 0이라 여기에 든다. */
	NO_SETUP("noSetup"),
	/** 대기 짧은 셀. 대기 = 앞 차들 표준시간 합 + 현재 작업 남은 시간 + 셋업 시간. */
	SHORTEST_WAIT("shortestWait"),
	/** 가까운 셀. 현재 위치에서 경로 거리. */
	NEAREST("nearest"),
	/** 파워트레인 전담 셀. 샤시 메리지 셀 하나는 HEV 전용, 하나는 EV 전용 — 맞는 셀만 후보로 남긴다. */
	POWERTRAIN_DEDICATED("powertrainDedicated");

	private final String code;

	CellRule(String code) {
		this.code = code;
	}

	@JsonValue
	public String code() {
		return code;
	}

	@JsonCreator
	public static CellRule fromCode(String code) {
		for (CellRule r : values()) {
			if (r.code.equals(code)) {
				return r;
			}
		}
		throw new IllegalArgumentException("알 수 없는 셀 선택 규칙: " + code);
	}
}
