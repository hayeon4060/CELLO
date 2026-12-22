package com.varion.cello.mes.estimate.model;

import java.time.OffsetDateTime;
import java.util.List;
import java.util.Objects;

/**
 * 주문에서 나온 차 1대.
 *
 * @param vehicleId 차량 id (예: V-0007)
 * @param orderId 주문 id
 * @param model 차종 코드
 * @param options 옵션 코드 목록 (작업시간에 영향)
 * @param dueAt 납기
 */
public record Vehicle(String vehicleId, String orderId, String model, List<String> options, OffsetDateTime dueAt) {

	public Vehicle {
		Objects.requireNonNull(vehicleId, "vehicleId");
		Objects.requireNonNull(model, "model");
		Objects.requireNonNull(dueAt, "dueAt");
		options = options == null ? List.of() : List.copyOf(options);
	}
}
