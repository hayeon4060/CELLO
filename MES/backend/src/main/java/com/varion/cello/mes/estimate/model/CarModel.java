package com.varion.cello.mes.estimate.model;

import java.util.List;
import java.util.Objects;

/**
 * 차종.
 *
 * @param model 차종 코드 (예: M03)
 * @param name 표시 이름
 * @param processFlow 거쳐 가는 셀 종류 순서. 필요 없는 공정은 아예 넣지 않는다
 */
public record CarModel(String model, String name, List<String> processFlow) {

	public CarModel {
		Objects.requireNonNull(model, "model");
		processFlow = List.copyOf(processFlow);
		if (processFlow.isEmpty()) {
			throw new IllegalArgumentException("processFlow가 비었음: " + model);
		}
	}
}
