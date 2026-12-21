package cello.plan;

import java.util.List;

/**
 * 전략 지시서의 ruleSetVersion이 없거나 이 계산기가 구현하지 않은 버전일 때. 다른 버전으로 바꿔 계산하지 않고 거부한다.
 * MES는 이 예외를 받으면 계산 결과 대신 오류(지원 버전 목록 포함)를 돌려준다.
 */
public final class UnsupportedRuleSetVersionException extends IllegalArgumentException {
    public final String requested;
    public final List<String> supported;

    UnsupportedRuleSetVersionException(String requested, List<String> supported) {
        super(requested == null || requested.isEmpty()
            ? "전략 지시서에 ruleSetVersion이 없습니다. 지원 버전: " + String.join(", ", supported)
            : "지원하지 않는 규칙 버전입니다: " + requested + " (지원 버전: " + String.join(", ", supported) + ")");
        this.requested = requested;
        this.supported = supported;
    }
}
