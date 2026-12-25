package com.varion.cello.mes.run;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;

import tools.jackson.databind.JsonNode;
import cello.plan.CellDowntime;

/**
 * docs/06 §5 사건 목록을 한 번 훑어 화면에 필요한 값으로 모은다.
 * 같은 코드로 예상 사건(계산기)과 실제 사건(Unreal)을 모으므로, 두 결과를 1:1로 비교할 수 있다.
 */
final class RunEvents {
	private RunEvents() {}

	record Ev(double t, String kind, String vehicleId, String cellId, String agvId, double durationSec,
			String from, String to, double distanceCm) {}

	/** 원인 하나: queue(셀 앞 대기) / agvBlock(AGV 정체) / setup(셋업) / cellBlock(다음 셀이 꽉 차 셀을 막음). */
	record Cause(String kind, String cellId, double sec) {}

	record Block(String kind, double at, double sec, String cellId, String agvId, String vehicleId) {}

	/** 지금 움직이는 AGV. 빈 차로 돌아가는 중이면 vehicleId가 null. */
	record Move(String vehicleId, String from, String to, double startT, double distanceCm) {}

	static final class Cell {
		String state = "IDLE";
		String vehicleId;
		int queue;
		double busySec;
		double downtimeAtWorkStart;
		double since = -1; // 작업·셋업 시작 시각(진행 중일 때만)
		double expectedEnd = -1; // 작업이 끝날 시각. 셋업 중에는 아직 모른다
		boolean inSetup; // cellCounts용. 기존 state=WORKING 계약은 유지한다.
	}

	static final class Summary {
		double lastT;
		final Map<String, Double> releasedAt = new HashMap<>();
		final Map<String, Double> completedAt = new LinkedHashMap<>();
		final Map<String, Cell> cells = new TreeMap<>();
		final Set<String> carryingAgvs = new HashSet<>();
		final Map<String, Move> moves = new TreeMap<>(); // agvId → 이동
		final Map<String, Map<String, Double>> causes = new HashMap<>(); // vehicleId → "kind|cellId" → 초
		final List<Block> blocks = new ArrayList<>();
		final CellDowntime downtime = new CellDowntime();

		double activeWork(String id, Cell cell, double time) {
			return cell.since < 0 ? 0 : Math.max(0, time - cell.since
					- (downtime.through(id, time) - cell.downtimeAtWorkStart));
		}

		int inProgress() {
			return (int) releasedAt.keySet().stream().filter(v -> !completedAt.containsKey(v)).count();
		}

		/** 셀 가동률 = (작업 + 셋업) / 지금까지 흐른 시간. 끝난 실행이면 마지막 완료 시각까지. */
		Map<String, Double> cellUtil() {
			Map<String, Double> out = new TreeMap<>();
			double span = Math.max(1, lastT);
			cells.forEach((id, c) -> {
				double busy = c.busySec + activeWork(id, c, lastT);
				out.put(id, Math.min(1, busy / span));
			});
			return out;
		}

		List<Cause> causesOf(String vehicleId) {
			List<Cause> out = new ArrayList<>();
			causes.getOrDefault(vehicleId, Map.of()).forEach((key, sec) -> {
				String[] p = key.split("\\|", -1);
				out.add(new Cause(p[0], p[1].isEmpty() ? null : p[1], Math.round(sec)));
			});
			out.sort((a, b) -> Double.compare(b.sec(), a.sec()));
			return out;
		}
	}

	static List<Ev> parse(JsonNode events) {
		List<Ev> out = new ArrayList<>();
		if (events == null || !events.isArray()) return out;
		for (JsonNode e : events) {
			if (!e.has("t") || !e.has("kind")) continue; // 모르는 모양은 건너뛴다. 원본은 run_batch에 남아 있다
			out.add(new Ev(e.get("t").asDouble(), e.get("kind").asString(), text(e, "vehicleId"),
					cell(text(e, "cellId")), text(e, "agvId"), number(e, "durationSec"),
					cell(text(e, "from")), cell(text(e, "to")), number(e, "distanceCm")));
		}
		return out;
	}

	private static double number(JsonNode e, String name) {
		return e.has(name) ? e.get(name).asDouble() : 0;
	}

	private static String text(JsonNode e, String name) {
		JsonNode v = e.get(name);
		return v == null || v.isNull() || v.asString().isEmpty() ? null : v.asString();
	}

	private static final Map<String, String> TYPE = Map.of("TRIM", "TR", "MRG", "CM", "FLEX", "FX", "FINAL", "FN", "INSP", "IN");

	/** 계산기·Unreal 셀 id(TRIM-02)를 화면 셀 id(TR-02)로. 이미 화면 모양이면 그대로. */
	static String cell(String id) {
		if (id == null) return null;
		int dash = id.indexOf('-');
		if (dash < 0) return id;
		String type = TYPE.get(id.substring(0, dash));
		return type == null ? id : type + id.substring(dash);
	}

	static Summary summarize(List<Ev> events) {
		Summary s = new Summary();
		Map<String, Double> queuedAt = new HashMap<>(); // vehicleId|cellId → 대기 시작
		Map<String, Double> blockAt = new HashMap<>(); // vehicle:<id> 또는 agv:<id> → 막힘 시작
		Map<String, String> agvVehicle = new HashMap<>();
		for (Ev e : events) {
			s.lastT = Math.max(s.lastT, e.t());
			Cell c = e.cellId() == null ? null : s.cells.computeIfAbsent(e.cellId(), k -> new Cell());
			switch (e.kind()) {
				case "cell.down" -> {
					if (c != null) s.downtime.down(e.cellId(), e.t());
				}
				case "cell.up" -> {
					if (c != null) {
						double stopped = s.downtime.up(e.cellId(), e.t());
						if (c.since >= 0) c.expectedEnd += stopped;
					}
				}
				case "vehicle.workDelayed" -> {
					if (c != null && c.since >= 0 && java.util.Objects.equals(c.vehicleId, e.vehicleId())) {
						c.expectedEnd += e.durationSec();
					}
				}
				case "vehicle.released" -> {
					s.releasedAt.putIfAbsent(e.vehicleId(), e.t());
					if (e.agvId() != null) { s.carryingAgvs.add(e.agvId()); agvVehicle.put(e.agvId(), e.vehicleId()); }
				}
				case "vehicle.queueIn" -> {
					if (c != null) { c.queue++; queuedAt.put(e.vehicleId() + "|" + e.cellId(), e.t()); }
				}
				case "vehicle.setup" -> {
					if (c != null) {
						c.state = "WORKING";
						c.inSetup = true;
						c.busySec += e.durationSec();
						add(s, e.vehicleId(), "setup", e.cellId(), e.durationSec());
					}
				}
				case "vehicle.cellIn" -> {
					if (c != null) {
						c.inSetup = false;
						Double q = queuedAt.remove(e.vehicleId() + "|" + e.cellId());
						if (q != null) { c.queue = Math.max(0, c.queue - 1); add(s, e.vehicleId(), "queue", e.cellId(), e.t() - q); }
						c.state = "WORKING";
						c.vehicleId = e.vehicleId();
						c.since = e.t();
						c.downtimeAtWorkStart = s.downtime.through(e.cellId(), e.t());
						c.expectedEnd = e.t() + e.durationSec();
					}
				}
				case "vehicle.cellOut" -> {
					if (c != null) {
						c.busySec += s.activeWork(e.cellId(), c, e.t());
						c.since = -1;
						c.state = "IDLE";
						c.vehicleId = null;
					}
				}
				case "vehicle.blockStart" -> {
					if (c != null) { c.state = "BLOCKED"; c.vehicleId = e.vehicleId(); }
					blockAt.put("vehicle:" + e.vehicleId(), e.t());
				}
				case "vehicle.blockEnd" -> {
					if (c != null && "BLOCKED".equals(c.state)) { c.state = "IDLE"; c.vehicleId = null; }
					Double b = blockAt.remove("vehicle:" + e.vehicleId());
					if (b != null) {
						add(s, e.vehicleId(), "cellBlock", e.cellId(), e.t() - b);
						s.blocks.add(new Block("cellBlock", b, e.t() - b, e.cellId(), null, e.vehicleId()));
					}
				}
				case "agv.blockStart" -> blockAt.put("agv:" + e.agvId(), e.t());
				case "agv.blockEnd" -> {
					Double b = blockAt.remove("agv:" + e.agvId());
					if (b != null) {
						String v = agvVehicle.get(e.agvId());
						if (v != null) add(s, v, "agvBlock", null, e.t() - b);
						s.blocks.add(new Block("agvBlock", b, e.t() - b, null, e.agvId(), v));
					}
				}
				case "vehicle.completed" -> s.completedAt.putIfAbsent(e.vehicleId(), e.t());
				case "agv.depart" -> s.moves.put(e.agvId(), new Move(e.vehicleId(), e.from(), e.to(), e.t(), e.distanceCm()));
				case "agv.arrive", "agv.returnEnd" -> s.moves.remove(e.agvId());
				case "agv.returnStart" -> {
					s.moves.put(e.agvId(), new Move(null, e.from(), e.to(), e.t(), e.distanceCm()));
					s.carryingAgvs.remove(e.agvId()); agvVehicle.remove(e.agvId());
				}
				default -> { /* 나머지(cellSelected, releaseWait …)는 화면에 아직 안 쓴다 */ }
			}
		}
		return s;
	}

	private static void add(Summary s, String vehicleId, String kind, String cellId, double sec) {
		if (vehicleId == null || sec <= 0) return;
		s.causes.computeIfAbsent(vehicleId, k -> new HashMap<>())
				.merge(kind + "|" + (cellId == null ? "" : cellId), sec, Double::sum);
	}
}
