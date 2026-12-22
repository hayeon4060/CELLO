package com.varion.cello.mes.estimate.model;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.List;

import org.junit.jupiter.api.Test;

class FactoryLayoutTest {

	private final FactoryLayout layout = Fixtures.layout();

	@Test
	void distanceUsesShortestPath() {
		// IN→T2 직접 20, IN→T1→M1→T2 = 10+15+5 = 30 → 20
		assertThat(layout.distanceM("ENTRY", "N-T2")).isEqualTo(20.0);
		// IN→M1: IN→T1→M1 = 25, IN→T2→M1 = 25
		assertThat(layout.distanceM("ENTRY", "N-M1")).isEqualTo(25.0);
		assertThat(layout.distanceM("N-I1", "ENTRY")).isEqualTo(35.0);
	}

	@Test
	void cellsOfTypeAreSortedById() {
		assertThat(layout.cellsOfType("TR")).extracting(Cell::cellId).containsExactly("TR-01", "TR-02");
	}

	@Test
	void unknownCellTypeIsRejected() {
		assertThatThrownBy(() -> new FactoryLayout(List.of(new CellType("TR", "트림", 0, 1)),
				List.of(new Cell("X-01", "X", "IN")), List.of(new FactoryLayout.Edge("IN", "OUT", 1)), "IN", "OUT"))
			.isInstanceOf(IllegalArgumentException.class);
	}

	@Test
	void cellNodeMustBeOnGraph() {
		assertThatThrownBy(() -> new FactoryLayout(List.of(new CellType("TR", "트림", 0, 1)),
				List.of(new Cell("TR-01", "TR", "N-??")), List.of(new FactoryLayout.Edge("IN", "OUT", 1)), "IN",
				"OUT"))
			.hasMessageContaining("N-??");
	}
}
