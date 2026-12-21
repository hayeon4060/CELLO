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

    private static void field(StringBuilder b, String name, String value) {
        if (!value.isEmpty()) b.append(", \"").append(name).append("\": ").append(Json.quote(value));
    }
}
