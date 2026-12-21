package cello.plan;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * Unreal 실적(docs/06 §5)을 받는 장부. 실행 하나(runId)에 하나를 만든다.
 *  - 같은 seq를 두 번 받으면 무시한다(DUPLICATE). 재전송 안전.
 *  - 순서가 건너뛰면 보관해 두고 빠진 seq를 알려 준다(GAP). 빠진 묶음이 오면 순서대로 반영한다.
 *  - 완료 보고의 lastSeq까지 모두 받았는지 확인한다. 빠진 게 있으면 완료로 치지 않고 MISSING으로 알린다.
 *  - 실행 KPI는 반영된 사건으로만 계산한다. 예정·예측 사건은 받지 않는다(확정 사건만).
 * 스레드 안전하지 않다. MES가 실행마다 직렬화해서 부른다.
 */
public final class ActualsLedger {
    public enum Result { ACCEPTED, DUPLICATE, GAP }

    private final Scenario sc;
    public final String inputHash;
    public final StrategySpec strategy;
    private final List<PlanSim.Event> events = new ArrayList<>();
    private final Map<Integer, List<PlanSim.Event>> pending = new TreeMap<>();
    private int applied;
    private boolean completed;
    private String completeStatus = "";
    private double endT;
    private int lastSeq;

    ActualsLedger(Scenario sc, String inputHash, StrategySpec strategy) {
        this.sc = sc;
        this.inputHash = inputHash;
        this.strategy = strategy;
    }

    /** 마지막으로 순서대로 반영한 seq(0이면 아직 없음). */
    public int appliedSeq() {
        return applied;
    }

    public int eventCount() {
        return events.size();
    }

    /** 묶음 하나를 받는다. 완료된 실행에는 더 받지 않는다(예외). */
    public Result accept(int seq, String eventsJson) {
        if (completed) throw new IllegalStateException("이미 완료 보고를 받은 실행입니다");
        if (seq <= applied || pending.containsKey(seq)) return Result.DUPLICATE;
        List<PlanSim.Event> batch = EventsJson.read(eventsJson);
        for (PlanSim.Event e : batch) {
            if (e.kind.startsWith("plan.") || e.kind.startsWith("preview.")) throw new IllegalArgumentException("예정 사건은 실적으로 받지 않습니다: " + e.kind);
        }
        pending.put(seq, batch);
        while (pending.containsKey(applied + 1)) {
            events.addAll(pending.remove(applied + 1));
            applied++;
        }
        return pending.isEmpty() ? Result.ACCEPTED : Result.GAP;
    }

    /** 아직 못 받은 seq 목록(받은 가장 큰 seq까지). */
    public List<Integer> missing() {
        List<Integer> out = new ArrayList<>();
        if (pending.isEmpty()) return out;
        int max = ((TreeMap<Integer, List<PlanSim.Event>>) pending).lastKey();
        for (int s = applied + 1; s <= max; s++) if (!pending.containsKey(s)) out.add(s);
        return out;
    }

    /** 완료 보고. lastSeq까지 다 받았으면 true. 빠진 것이 있으면 false(missing()으로 확인). */
    public boolean complete(String status, double endT, int lastSeq) {
        this.completeStatus = status;
        this.endT = endT;
        this.lastSeq = lastSeq;
        if (applied != lastSeq || !pending.isEmpty()) return false;
        completed = true;
        return true;
    }

    public boolean isComplete() {
        return completed;
    }

    /** 반영된 사건으로 실행 KPI를 계산한다. 모든 차량이 완료되지 않았으면 finished=false. */
    public Kpi executedKpi() {
        Kpi k = KpiCalculator.compute(sc, events, false, 0);
        k.finished = k.completed == k.vehicles;
        return k;
    }

    public String executedJson() {
        Kpi k = executedKpi();
        return "{\"inputHash\": " + Json.quote(inputHash) + ", \"strategy\": " + strategy.toJson()
            + ", \"status\": " + Json.quote(completeStatus) + ", \"appliedSeq\": " + applied + ", \"kpi\": " + k.toJson() + "}";
    }
}
