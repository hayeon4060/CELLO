package cello.plan;

import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** 방향을 지키는 최단 거리(다익스트라). 비교에는 거리만 쓴다. */
final class Routes {
    private final List<String> ids = new ArrayList<>();
    private final Map<String, Integer> index = new HashMap<>();
    private final List<List<double[]>> out = new ArrayList<>();
    private final Map<Integer, double[]> cache = new HashMap<>();

    Routes(Collection<String> points) {
        ids.addAll(points);
        for (int k = 0; k < ids.size(); k++) {
            index.put(ids.get(k), k);
            out.add(new ArrayList<>());
        }
    }

    void addEdge(String from, String to, double distance) {
        out.get(index.get(from)).add(new double[] {index.get(to), distance});
    }

    /** 갈 수 없으면 -1. */
    double distance(String from, String to) {
        Integer source = index.get(from);
        Integer target = index.get(to);
        if (source == null || target == null) return -1;
        double[] dist = cache.computeIfAbsent(source, this::run);
        return dist[target] == Double.MAX_VALUE ? -1 : dist[target];
    }

    private double[] run(int source) {
        double[] dist = new double[ids.size()];
        java.util.Arrays.fill(dist, Double.MAX_VALUE);
        boolean[] done = new boolean[ids.size()];
        dist[source] = 0;
        while (true) {
            int best = -1;
            for (int k = 0; k < dist.length; k++) {
                if (!done[k] && dist[k] != Double.MAX_VALUE && (best < 0 || dist[k] < dist[best])) best = k;
            }
            if (best < 0) return dist;
            done[best] = true;
            for (double[] e : out.get(best)) {
                int to = (int) e[0];
                dist[to] = Math.min(dist[to], dist[best] + e[1]);
            }
        }
    }
}
