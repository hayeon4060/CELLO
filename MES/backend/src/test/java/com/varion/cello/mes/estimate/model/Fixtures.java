package com.varion.cello.mes.estimate.model;

import java.time.OffsetDateTime;
import java.util.List;
import java.util.Map;

/** 테스트용 작은 공장: TR 2개, CM 1개, IN 1개. 실제 공장 값이 아니다. */
final class Fixtures {

	static final OffsetDateTime START = OffsetDateTime.parse("2026-12-15T08:00:00+09:00");

	static FactoryLayout layout() {
		return new FactoryLayout(
				List.of(new CellType("TR", "트림", 300, 2), new CellType("CM", "샤시 메리지", 600, 1),
						new CellType("IN", "검차", 0, 1)),
				List.of(new Cell("TR-02", "TR", "N-T2"), new Cell("TR-01", "TR", "N-T1"),
						new Cell("CM-01", "CM", "N-M1"), new Cell("IN-01", "IN", "N-I1")),
				List.of(new FactoryLayout.Edge("ENTRY", "N-T1", 10), new FactoryLayout.Edge("ENTRY", "N-T2", 20),
						new FactoryLayout.Edge("N-T1", "N-M1", 15), new FactoryLayout.Edge("N-T2", "N-M1", 5),
						new FactoryLayout.Edge("N-M1", "N-I1", 10), new FactoryLayout.Edge("N-I1", "OUT", 5),
						new FactoryLayout.Edge("OUT", "ENTRY", 30)),
				"ENTRY", "OUT");
	}

	static Map<String, CarModel> models() {
		return Map.of(
				"M01", new CarModel("M01", "HEV", List.of("TR", "CM", "IN")),
				"M03", new CarModel("M03", "소형 EV", List.of("TR", "IN")));
	}

	static StdTimeTable stdTimes() {
		return StdTimeTable.of(
				List.of(new StdTimeTable.Base("M01", "TR", 1200), new StdTimeTable.Base("M01", "CM", 900),
						new StdTimeTable.Base("M01", "IN", 300), new StdTimeTable.Base("M03", "TR", 1000),
						new StdTimeTable.Base("M03", "IN", 300)),
				List.of(new StdTimeTable.OptionAdd("SUNROOF", "TR", null, 180),
						new StdTimeTable.OptionAdd("SUNROOF", "TR", "M03", 120),
						new StdTimeTable.OptionAdd("HUD", "IN", null, 60)));
	}

	static List<Vehicle> vehicles() {
		return List.of(
				new Vehicle("V-0001", "O-1", "M01", List.of("SUNROOF", "HUD"), START.plusHours(4)),
				new Vehicle("V-0002", "O-2", "M03", List.of("SUNROOF"), START.plusHours(3)),
				new Vehicle("V-0003", "O-2", "M03", List.of(), START.plusHours(3)));
	}

	private Fixtures() {
	}
}
