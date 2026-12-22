package cello.plan;

/** 전략이 투입 시점·후보 범위를 정할 때 읽는 공장 상태(읽기 전용). */
interface View {
    double now();

    /** 공정 종류별 (총 표준 작업시간 ÷ 셀 수)가 가장 큰 종류. 실행 시작 때 한 번 정한다. */
    String bottleneckType();

    /** 그 종류 셀들에 예약된 차량 수(오는 중 + 대기 + 작업 중). */
    int inFlowAt(String type);

    /** 그 종류 셀들의 수용량 = 셀 수 × (1 + 버퍼). */
    int capacityAt(String type);

    /** 투입 대기 차량 k의 납기 여유 = 납기 − (지금 + 전체 남은 표준시간). 납기가 없으면 Candidate.NO_DUE. */
    double slackNow(int vehicle);

    String modelOf(int vehicle);

    /** 병목 종류 셀 수. */
    int bottleneckCells();

    /** 병목 종류 셀에서 fromModel 다음에 toModel을 하면 드는 셋업 시간(초). fromModel이 비어 있으면 0. */
    double bottleneckSetup(String fromModel, String toModel);
}
