package cello.plan;

/** 셀 앞에서 작업 시작을 기다리는 차량. 셀이 비었을 때 누구를 받을지 전략이 고른다. */
final class Queued {
    int vehicle;
    double arrivedAt;
    int seq;
    String model;
    /** 이 셀에서 할 작업시간. */
    double work;
    double slack;
    boolean required;
}
