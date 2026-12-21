package cello.plan;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * 전략 지시서. 백엔드가 Unreal에 보내는 "무엇을 어떤 규칙으로" 계약의 Java 표현이다.
 * 투입 순서·시각은 담지 않는다. docs/09_스케줄링_전략_규칙.md 참고.
 */
public final class StrategySpec {
    public static final String RULE_SET_VERSION = "0.1.0-draft";

    public final String strategyId;
    public final String ruleSetVersion;
    public final Map<String, Double> params = new LinkedHashMap<>();
    /** 사용자가 지정한 필수 주문 ID(orderId). 해당 주문의 차량을 먼저 투입한다. */
    public final Set<String> requiredOrderIds = new LinkedHashSet<>();

    public StrategySpec(String strategyId, String ruleSetVersion) {
        this.strategyId = strategyId;
        this.ruleSetVersion = ruleSetVersion;
    }

    public static StrategySpec of(String strategyId) {
        return new StrategySpec(strategyId, RULE_SET_VERSION);
    }

    public StrategySpec with(String name, double value) {
        params.put(name, value);
        return this;
    }

    public StrategySpec required(String orderId) {
        requiredOrderIds.add(orderId);
        return this;
    }

    /** 파라미터 값. 없으면 fallback. */
    public double param(String name, double fallback) {
        Double v = params.get(name);
        return v == null ? fallback : v;
    }

    /** {"strategyId":"SETUP","ruleSetVersion":"0.1.0-draft","params":{"setupWeight":10},"requiredOrderIds":["O-0001"]} */
    public static StrategySpec fromJson(String text) {
        Map<String, Object> m = Json.object(Json.parse(text));
        StrategySpec s = new StrategySpec((String) m.get("strategyId"),
            m.containsKey("ruleSetVersion") ? (String) m.get("ruleSetVersion") : RULE_SET_VERSION);
        if (m.containsKey("params")) for (Map.Entry<String, Object> e : Json.object(m.get("params")).entrySet()) s.params.put(e.getKey(), Scenario.num(e.getValue()));
        if (m.containsKey("requiredOrderIds")) for (Object o : Json.array(m.get("requiredOrderIds"))) s.requiredOrderIds.add((String) o);
        return s;
    }

    public String toJson() {
        StringBuilder b = new StringBuilder("{\"strategyId\": ").append(Json.quote(strategyId))
            .append(", \"ruleSetVersion\": ").append(Json.quote(ruleSetVersion)).append(", \"params\": {");
        boolean first = true;
        for (Map.Entry<String, Double> e : params.entrySet()) {
            b.append(first ? "" : ", ").append(Json.quote(e.getKey())).append(": ").append(e.getValue());
            first = false;
        }
        b.append("}, \"requiredOrderIds\": [");
        List<String> ids = new ArrayList<>(requiredOrderIds);
        for (int k = 0; k < ids.size(); k++) b.append(k == 0 ? "" : ", ").append(Json.quote(ids.get(k)));
        return b.append("]}").toString();
    }
}
