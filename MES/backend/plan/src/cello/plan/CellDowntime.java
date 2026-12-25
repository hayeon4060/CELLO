package cello.plan;

import java.util.HashMap;
import java.util.Map;

/** Elapsed downtime from ordered actual events, including an outage still in progress. */
public final class CellDowntime {
    private final Map<String, Double> downSince = new HashMap<>();
    private final Map<String, Double> elapsed = new HashMap<>();

    public void down(String cellId, double time) {
        downSince.putIfAbsent(cellId, time);
    }

    public double up(String cellId, double time) {
        Double since = downSince.remove(cellId);
        if (since == null) return 0;
        double duration = Math.max(0, time - since);
        elapsed.merge(cellId, duration, Double::sum);
        return duration;
    }

    public double through(String cellId, double time) {
        return elapsed.getOrDefault(cellId, 0.0) + ongoing(cellId, time);
    }

    public double ongoing(String cellId, double time) {
        Double since = downSince.get(cellId);
        return since == null ? 0 : Math.max(0, time - since);
    }
}
