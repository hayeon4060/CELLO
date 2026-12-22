package com.varion.cello.mes.estimate.model;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;

class EstimateInputTest {

	private EstimateInput input(Levers levers) {
		return new EstimateInput(Fixtures.START, Fixtures.layout(), Fixtures.models(), Fixtures.stdTimes(), 1.0,
				Fixtures.vehicles(), levers);
	}

	private Levers levers(List<String> order) {
		return new Levers(order, Map.of(), null, 2, Map.of("TR", 1));
	}

	@Test
	void jobsFollowReleaseOrderWithComputedTimes() {
		EstimateInput in = input(levers(List.of("V-0002", "V-0001", "V-0003")));

		assertThat(in.jobs()).extracting(VehicleJob::vehicleId).containsExactly("V-0002", "V-0001", "V-0003");
		assertThat(in.jobs()).extracting(VehicleJob::releaseSeq).containsExactly(1, 2, 3);

		VehicleJob v2 = in.jobs().get(0);
		assertThat(v2.flow()).containsExactly("TR", "IN");
		assertThat(v2.stdSec()).containsEntry("TR", 1120).containsEntry("IN", 300);
		assertThat(v2.dueT()).isEqualTo(3 * 3600);
	}

	@Test
	void defaultRulesAndBuffers() {
		EstimateInput in = input(levers(List.of("V-0001", "V-0002", "V-0003")));
		assertThat(in.levers().cellRules()).containsExactly(CellRule.NO_SETUP, CellRule.SHORTEST_WAIT, CellRule.NEAREST);
		assertThat(in.levers().bufferOf(in.layout().cellType("TR"))).isEqualTo(1); // 레버 값
		assertThat(in.levers().bufferOf(in.layout().cellType("CM"))).isEqualTo(1); // 기본값
	}

	@Test
	void travelTimeIsDistanceOverSpeed() {
		EstimateInput in = new EstimateInput(Fixtures.START, Fixtures.layout(), Fixtures.models(),
				Fixtures.stdTimes(), 0.5, Fixtures.vehicles(), levers(List.of("V-0001", "V-0002", "V-0003")));
		assertThat(in.travelSec("ENTRY", "N-T1")).isEqualTo(20.0);
	}

	@Test
	void releaseOrderMustCoverAllVehicles() {
		assertThatThrownBy(() -> input(levers(List.of("V-0001", "V-0002"))))
			.hasMessageContaining("투입 순서");
	}

	@Test
	void bufferOutOfRangeIsRejected() {
		assertThatThrownBy(() -> new Levers(List.of("V-0001"), null, null, 2, Map.of("TR", 4)))
			.hasMessageContaining("0~3");
	}

	@Test
	void unknownModelIsRejected() {
		var vs = List.of(new Vehicle("V-9", "O-9", "X99", List.of(), Fixtures.START.plusHours(1)));
		assertThatThrownBy(() -> new EstimateInput(Fixtures.START, Fixtures.layout(), Fixtures.models(),
				Fixtures.stdTimes(), 1.0, vs, levers(List.of("V-9"))))
			.hasMessageContaining("X99");
	}

	@Test
	void cellRuleCodesMatchApi() {
		assertThat(CellRule.fromCode("shortestWait")).isEqualTo(CellRule.SHORTEST_WAIT);
		assertThat(CellRule.NEAREST.code()).isEqualTo("nearest");
	}
}
