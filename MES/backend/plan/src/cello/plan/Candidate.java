package cello.plan;

/** 의사결정 시점의 (차량, 셀) 후보 1쌍과 그 예상값. 전략은 이 값만 보고 점수를 낸다. */
final class Candidate {
    static final double NO_DUE = 1e12;

    int vehicle;
    int cell;
    /** 투입 순서 번호(계획 줄 순서). 동점과 FIFO에 쓴다. */
    int seq;
    boolean required;
    /** v0.4 납기 보호(dueGuard): EDD 예상 완료가 납기 − 여유보다 늦은 투입 대기 차량. */
    boolean atRisk;
    /** 납기(초). 납기가 없으면 NO_DUE. */
    double dueSec = NO_DUE;

    /** 셀이 비기까지 예상 대기(내 셋업 제외), 내 셋업, 내 작업시간. */
    double waitBefore;
    double setup;
    double work;
    /** AGV가 셀에 닿는 시각, 작업(셋업) 시작 시각, 이 공정 완료 시각 f. */
    double arrival;
    double start;
    double f;
    /** 다음 공정 셀들의 예상 대기 w. 마지막 공정이면 0. */
    double w;
    /** 이 공정 이후 남은 표준 작업시간 합. */
    double remaining;
    /** 납기 여유(차량 기준): 납기 − (지금 + 남은 표준시간 합). 납기가 없으면 NO_DUE. */
    double vehicleSlack;
    /** 납기 여유(쌍 기준): 납기 − (f + 남은 표준시간 합). 납기가 없으면 NO_DUE. */
    double pairSlack;
    String model = "";
    double distance;
    /** 이 공정 + 남은 공정의 표준 작업시간 합. */
    double totalWork;
    /** 임계비율 = (납기 − 지금) ÷ totalWork. 1보다 작으면 표준시간만으로도 납기를 못 맞춘다. 납기가 없으면 NO_DUE. */
    double criticalRatio;
    /** 이 셀이 지금까지 받은 작업 누적, 같은 종류 셀 평균. */
    double cellAssigned;
    /** v0.4: 이 셀에 배정한 대수, 배정 때 예상한 셋업 누적. */
    int cellAssignedCount;
    double cellAssignedSetup;
    double typeMeanAssigned;
    /** v0.5: 지금 공정부터 병목 공정 앞까지 남은 표준 작업 합(병목을 지났으면 0), 병목 공정 뒤 표준 작업 합(병목을 지났으면 남은 작업 전부). */
    double bnHead;
    double bnTail;
    /** v0.5: 병목 공정 작업시간(병목을 지났으면 0). */
    double bnWork;
}
