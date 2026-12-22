package com.varion.cello.mes.estimate.model;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.PriorityQueue;

/**
 * 공장 레이아웃 — 셀, 셀 종류, AGV 경로 그래프.
 *
 * <p>노드 사이 거리는 경로 그래프 최단 경로(Unreal과 같음)로 미리 계산해 둔다.
 * 추정 엔진은 이동시간 = 거리 ÷ AGV 평균 속도로 쓴다(정체 없음).
 */
public final class FactoryLayout {

	/** 경로 그래프 간선. 양방향. */
	public record Edge(String from, String to, double lengthM) {
	}

	private final Map<String, CellType> cellTypes;
	private final Map<String, Cell> cells;
	private final Map<String, List<Cell>> cellsByType;
	private final String releaseNodeId;
	private final String exitNodeId;
	private final Map<String, Map<String, Double>> distM;

	public FactoryLayout(List<CellType> cellTypes, List<Cell> cells, List<Edge> edges,
			String releaseNodeId, String exitNodeId) {
		this.releaseNodeId = Objects.requireNonNull(releaseNodeId, "releaseNodeId");
		this.exitNodeId = Objects.requireNonNull(exitNodeId, "exitNodeId");

		Map<String, CellType> types = new LinkedHashMap<>();
		for (CellType t : cellTypes) {
			if (types.put(t.code(), t) != null) {
				throw new IllegalArgumentException("셀 종류 중복: " + t.code());
			}
		}
		this.cellTypes = Collections.unmodifiableMap(types);

		Map<String, Cell> byId = new LinkedHashMap<>();
		Map<String, List<Cell>> byType = new HashMap<>();
		List<Cell> sorted = new ArrayList<>(cells);
		sorted.sort((a, b) -> a.cellId().compareTo(b.cellId())); // 동점이면 셀 id 순
		for (Cell c : sorted) {
			if (!types.containsKey(c.cellType())) {
				throw new IllegalArgumentException("알 수 없는 셀 종류 " + c.cellType() + " (셀 " + c.cellId() + ")");
			}
			if (byId.put(c.cellId(), c) != null) {
				throw new IllegalArgumentException("셀 id 중복: " + c.cellId());
			}
			byType.computeIfAbsent(c.cellType(), k -> new ArrayList<>()).add(c);
		}
		byType.replaceAll((k, v) -> List.copyOf(v));
		this.cells = Collections.unmodifiableMap(byId);
		this.cellsByType = Collections.unmodifiableMap(byType);

		this.distM = shortestPaths(edges);
		List<String> needed = new ArrayList<>();
		needed.add(releaseNodeId);
		needed.add(exitNodeId);
		byId.values().forEach(c -> needed.add(c.nodeId()));
		for (String n : needed) {
			if (!distM.containsKey(n)) {
				throw new IllegalArgumentException("경로 그래프에 없는 노드: " + n);
			}
		}
	}

	private static Map<String, Map<String, Double>> shortestPaths(List<Edge> edges) {
		Map<String, Map<String, Double>> adj = new HashMap<>();
		for (Edge e : edges) {
			if (e.lengthM() < 0) {
				throw new IllegalArgumentException("간선 길이는 0 이상: " + e);
			}
			adj.computeIfAbsent(e.from(), k -> new HashMap<>()).merge(e.to(), e.lengthM(), Math::min);
			adj.computeIfAbsent(e.to(), k -> new HashMap<>()).merge(e.from(), e.lengthM(), Math::min);
		}
		Map<String, Map<String, Double>> all = new HashMap<>();
		for (String src : adj.keySet()) {
			Map<String, Double> dist = new HashMap<>();
			PriorityQueue<Map.Entry<String, Double>> pq = new PriorityQueue<>(Map.Entry.comparingByValue());
			dist.put(src, 0.0);
			pq.add(Map.entry(src, 0.0));
			while (!pq.isEmpty()) {
				var cur = pq.poll();
				if (cur.getValue() > dist.get(cur.getKey())) {
					continue;
				}
				for (var nb : adj.getOrDefault(cur.getKey(), Map.of()).entrySet()) {
					double nd = cur.getValue() + nb.getValue();
					if (nd < dist.getOrDefault(nb.getKey(), Double.MAX_VALUE)) {
						dist.put(nb.getKey(), nd);
						pq.add(Map.entry(nb.getKey(), nd));
					}
				}
			}
			all.put(src, dist);
		}
		return all;
	}

	/** 두 노드 사이 최단 거리(m). 이어져 있지 않으면 예외. */
	public double distanceM(String fromNode, String toNode) {
		Double d = distM.getOrDefault(fromNode, Map.of()).get(toNode);
		if (d == null) {
			throw new IllegalStateException("경로 없음: " + fromNode + " → " + toNode);
		}
		return d;
	}

	public CellType cellType(String code) {
		CellType t = cellTypes.get(code);
		if (t == null) {
			throw new IllegalArgumentException("알 수 없는 셀 종류: " + code);
		}
		return t;
	}

	/** 그 종류 셀 목록, 셀 id 순. */
	public List<Cell> cellsOfType(String code) {
		return cellsByType.getOrDefault(code, List.of());
	}

	public Map<String, CellType> cellTypes() {
		return cellTypes;
	}

	public Map<String, Cell> cells() {
		return cells;
	}

	public String releaseNodeId() {
		return releaseNodeId;
	}

	public String exitNodeId() {
		return exitNodeId;
	}
}
