package cello.plan;

import java.util.List;

/** docs/06 §5 형식의 사건 JSON. */
final class EventsJson {
    private EventsJson() {}

    static String write(String runId, List<PlanSim.Event> events) {
        StringBuilder b = new StringBuilder();
        b.append("{\n  \"runId\": ").append(Json.quote(runId == null ? "" : runId)).append(",\n  \"events\": [");
        boolean first = true;
        for (PlanSim.Event e : events) {
            b.append(first ? "\n    {" : ",\n    {");
            first = false;
            b.append("\"t\": ").append(e.t).append(", \"kind\": ").append(Json.quote(e.kind));
            field(b, "vehicleId", e.vehicleId);
            field(b, "agvId", e.agvId);
            field(b, "cellId", e.cellId);
            field(b, "rule", e.rule);
            field(b, "from", e.from);
            field(b, "to", e.to);
            field(b, "fromModel", e.fromModel);
            field(b, "toModel", e.toModel);
            if (e.durationSec > 0) b.append(", \"durationSec\": ").append(e.durationSec);
            if (e.dueSec >= 0) b.append(", \"dueSec\": ").append(e.dueSec).append(", \"marginSec\": ").append(e.marginSec);
            b.append("}");
        }
        return b.append("\n  ]\n}\n").toString();
    }

    /** {"events":[...]} 또는 [...] 형식의 사건 목록을 읽는다(docs/06 §5 실적 묶음과 같은 필드). */
    static List<PlanSim.Event> read(String text) {
        Object root = Json.parse(text);
        List<Object> items = root instanceof java.util.Map ? Json.array(Json.object(root).get("events")) : Json.array(root);
        List<PlanSim.Event> out = new java.util.ArrayList<>();
        for (Object o : items) {
            java.util.Map<String, Object> m = Json.object(o);
            PlanSim.Event e = new PlanSim.Event();
            e.t = Scenario.num(m.get("t"));
            e.kind = (String) m.get("kind");
            e.vehicleId = str(m, "vehicleId");
            e.agvId = str(m, "agvId");
            e.cellId = str(m, "cellId");
            e.rule = str(m, "rule");
            e.from = str(m, "from");
            e.to = str(m, "to");
            e.fromModel = str(m, "fromModel");
            e.toModel = str(m, "toModel");
            if (m.get("durationSec") != null) e.durationSec = Scenario.num(m.get("durationSec"));
            if (m.get("dueSec") != null) e.dueSec = Scenario.num(m.get("dueSec"));
            if (m.get("marginSec") != null) e.marginSec = Scenario.num(m.get("marginSec"));
            out.add(e);
        }
        return out;
    }

    private static String str(java.util.Map<String, Object> m, String key) {
        Object v = m.get(key);
        return v == null ? "" : (String) v;
    }

    private static void field(StringBuilder b, String name, String value) {
        if (!value.isEmpty()) b.append(", \"").append(name).append("\": ").append(Json.quote(value));
    }
}
