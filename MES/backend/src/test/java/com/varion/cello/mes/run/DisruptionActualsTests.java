package com.varion.cello.mes.run;

import static org.assertj.core.api.Assertions.assertThat;

import java.util.List;

import org.junit.jupiter.api.Test;

class DisruptionActualsTests {
	@Test
	void excludesOutagesAndKeepsActualExtendedWork() {
		var events = List.of(event(10, "vehicle.cellIn", 40),
				event(20, "vehicle.workDelayed", 20), event(30, "cell.down", 1000),
				event(60, "cell.up", 30), event(100, "vehicle.cellOut", 0));
		var paused = RunEvents.summarize(events.subList(0, 3));
		assertThat(paused.cells.get("TR-01").expectedEnd).isEqualTo(70);
		var restored = RunEvents.summarize(events.subList(0, 4));
		assertThat(restored.cells.get("TR-01").expectedEnd).isEqualTo(100);
		assertThat(restored.cellUtil().get("TR-01")).isEqualTo(20.0 / 60);
		var finished = RunEvents.summarize(events);
		assertThat(finished.cells.get("TR-01").busySec).isEqualTo(60);
		assertThat(finished.cellUtil().get("TR-01")).isEqualTo(0.6);
	}

	private static RunEvents.Ev event(double time, String kind, double duration) {
		return new RunEvents.Ev(time, kind, "V-1", "TR-01", "AGV-01", duration, null, null, 0);
	}
}
