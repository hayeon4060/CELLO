package com.varion.cello.mes.estimate.model;

import java.time.Duration;
import java.time.OffsetDateTime;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.Set;

/**
 * 빠른 추정 엔진에 넘기는 입력 한 벌 — 기준정보 + 차량 + 후보 스케줄(레버).
 *
 * <p>만들 때 서로 맞는지 모두 검사하고, 차마다 표준시간을 계산해 투입 순서대로 {@link #jobs()}에 둔다.
 * 같은 입력이면 엔진 결과도 항상 같다(랜덤 없음).
 */
public final class EstimateInput {

	private final OffsetDateTime startAt;
	private final FactoryLayout layout;
	private final double agvSpeedMps;
	private final Levers levers;
	private final List<VehicleJob> jobs;

	public EstimateInput(OffsetDateTime startAt, FactoryLayout layout, Map<String, CarModel> models,
			StdTimeTable stdTimes, double agvSpeedMps, List<Vehicle> vehicles, Levers levers) {
		this.startAt = Objects.requireNonNull(startAt, "startAt");
		this.layout = Objects.requireNonNull(layout, "layout");
		this.levers = Objects.requireNonNull(levers, "levers");
		if (agvSpeedMps <= 0) {
			throw new IllegalArgumentException("AGV 속도는 0보다 커야 함: " + agvSpeedMps);
		}
		this.agvSpeedMps = agvSpeedMps;

		Map<String, Vehicle> byId = new LinkedHashMap<>();
		for (Vehicle v : vehicles) {
			if (byId.put(v.vehicleId(), v) != null) {
				throw new IllegalArgumentException("차량 id 중복: " + v.vehicleId());
			}
		}
		Set<String> ordered = new HashSet<>(levers.releaseOrder());
		if (!ordered.equals(byId.keySet())) {
			throw new IllegalArgumentException("투입 순서와 차량 목록이 다름");
		}
		for (String bufType : levers.bufferSize().keySet()) {
			layout.cellType(bufType);
		}

		List<VehicleJob> list = new ArrayList<>();
		int seq = 1;
		for (String id : levers.releaseOrder()) {
			Vehicle v = byId.get(id);
			CarModel m = models.get(v.model());
			if (m == null) {
				throw new IllegalArgumentException("알 수 없는 차종 " + v.model() + " (차 " + id + ")");
			}
			for (String type : m.processFlow()) {
				if (layout.cellsOfType(type).isEmpty()) {
					throw new IllegalArgumentException("공장에 " + type + " 셀이 없음 (차종 " + m.model() + ")");
				}
			}
			Map<String, Integer> std = Collections.unmodifiableMap(
					stdTimes.stdSecFor(m.model(), m.processFlow(), v.options()));
			long dueT = Duration.between(startAt, v.dueAt()).getSeconds();
			list.add(new VehicleJob(v, seq++, levers.releaseAt().get(id), dueT, m.processFlow(), std));
		}
		this.jobs = List.copyOf(list);
	}

	/** 두 노드 사이 AGV 평균 이동시간(초). 정체 없음. */
	public double travelSec(String fromNode, String toNode) {
		return layout.distanceM(fromNode, toNode) / agvSpeedMps;
	}

	public OffsetDateTime startAt() {
		return startAt;
	}

	public FactoryLayout layout() {
		return layout;
	}

	public double agvSpeedMps() {
		return agvSpeedMps;
	}

	public Levers levers() {
		return levers;
	}

	/** 투입 순서대로. */
	public List<VehicleJob> jobs() {
		return jobs;
	}
}
