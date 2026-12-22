package com.varion.cello.mes.estimate.model;

import java.util.Objects;

/**
 * 셀 1개. 같은 종류 셀은 서로 바꿔 쓸 수 있는 병렬 셀이다(트림 1·2·3 등).
 *
 * @param cellId 공장 안에서 유일한 id (예: TR-02)
 * @param cellType 셀 종류 코드
 * @param nodeId AGV 경로 그래프에서 이 셀 입구 노드 (거리 계산용)
 */
public record Cell(String cellId, String cellType, String nodeId) {

	public Cell {
		Objects.requireNonNull(cellId, "cellId");
		Objects.requireNonNull(cellType, "cellType");
		Objects.requireNonNull(nodeId, "nodeId");
	}
}
