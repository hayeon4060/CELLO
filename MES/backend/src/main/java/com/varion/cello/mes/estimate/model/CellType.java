package com.varion.cello.mes.estimate.model;

import java.util.Objects;

/**
 * 셀 종류 (예: TR, CM, FX, FN, IN).
 *
 * @param code 셀 종류 코드
 * @param name 화면 표시 이름
 * @param setupSec 직전과 다른 차종을 받을 때 붙는 셋업 시간. 셀을 처음 쓸 때는 0
 * @param defaultBuffer 레버로 따로 안 주면 쓰는 입구 버퍼 크기 (0~3)
 */
public record CellType(String code, String name, int setupSec, int defaultBuffer) {

	public CellType {
		Objects.requireNonNull(code, "code");
		if (setupSec < 0) {
			throw new IllegalArgumentException("setupSec는 0 이상: " + code);
		}
		Levers.checkBuffer(code, defaultBuffer);
	}
}
