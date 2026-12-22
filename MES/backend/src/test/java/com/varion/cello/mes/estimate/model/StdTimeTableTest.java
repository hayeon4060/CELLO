package com.varion.cello.mes.estimate.model;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

import java.util.List;

import org.junit.jupiter.api.Test;

class StdTimeTableTest {

	private final StdTimeTable table = Fixtures.stdTimes();

	@Test
	void noOptionsGivesBaseTimes() {
		assertThat(table.stdSecFor("M01", List.of("TR", "CM", "IN"), List.of()))
			.containsExactly(
					org.assertj.core.api.Assertions.entry("TR", 1200),
					org.assertj.core.api.Assertions.entry("CM", 900),
					org.assertj.core.api.Assertions.entry("IN", 300));
	}

	@Test
	void optionsAddToMatchingCellTypes() {
		var std = table.stdSecFor("M01", List.of("TR", "CM", "IN"), List.of("SUNROOF", "HUD"));
		assertThat(std).containsEntry("TR", 1380).containsEntry("CM", 900).containsEntry("IN", 360);
	}

	@Test
	void modelSpecificOptionTimeWinsOverGeneric() {
		var std = table.stdSecFor("M03", List.of("TR", "IN"), List.of("SUNROOF"));
		assertThat(std).containsEntry("TR", 1120);
	}

	@Test
	void unknownOptionAddsNothing() {
		var std = table.stdSecFor("M03", List.of("TR", "IN"), List.of("TOW"));
		assertThat(std).containsEntry("TR", 1000).containsEntry("IN", 300);
	}

	@Test
	void missingBaseTimeIsRejected() {
		assertThatThrownBy(() -> table.stdSecFor("M03", List.of("TR", "CM"), List.of()))
			.isInstanceOf(IllegalArgumentException.class)
			.hasMessageContaining("M03/CM");
	}

	@Test
	void negativeTotalIsRejected() {
		var t = StdTimeTable.of(List.of(new StdTimeTable.Base("M01", "TR", 100)),
				List.of(new StdTimeTable.OptionAdd("X", "TR", null, -200)));
		assertThatThrownBy(() -> t.stdSecFor("M01", List.of("TR"), List.of("X")))
			.isInstanceOf(IllegalArgumentException.class);
	}
}
