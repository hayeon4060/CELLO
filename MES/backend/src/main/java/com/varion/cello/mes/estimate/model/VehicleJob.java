package com.varion.cello.mes.estimate.model;

import java.util.List;
import java.util.Map;

/**
 * 엔진이 바로 쓰는 차 1대의 작업 — 표준시간이 계산된 상태.
 * 작업지시(docs/06 §4)의 차량 항목과 같은 값이 된다.
 *
 * @param releaseSeq 투입 순서 (1부터). 동시 사건 처리 순서에도 쓴다
 * @param releaseAt 투입 가능 시각(초), 없으면 null
 * @param dueT 납기(시작부터 초)
 * @param flow 거쳐 갈 셀 종류 순서
 * @param stdSec 셀 종류 → 표준시간(초)
 */
public record VehicleJob(Vehicle vehicle, int releaseSeq, Integer releaseAt, long dueT,
		List<String> flow, Map<String, Integer> stdSec) {

	public String vehicleId() {
		return vehicle.vehicleId();
	}

	public String model() {
		return vehicle.model();
	}
}
