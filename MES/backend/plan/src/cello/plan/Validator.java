package cello.plan;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** 사건 목록이 공통 운영 규칙(물리 제약)을 지켰는지 확인한다. 위반이 없으면 빈 목록. */
final class Validator {
    private Validator() {}

    static List<String> check(Scenario sc, List<PlanSim.Event> events) {
        List<String> out = new ArrayList<>();
        Map<String, Scenario.CellDef> cellById = new HashMap<>();
        for (Scenario.CellDef c : sc.cells) cellById.put(c.id, c);
        Map<String, String> modelOf = new HashMap<>();
        for (Scenario.VehicleOrder v : sc.vehicles) modelOf.put(v.id, v.model);

        Map<String, List<String>> visited = new HashMap<>();
        Map<String, String> occupant = new HashMap<>();      // 셀 → 지금 들어 있는 차
        Map<String, Set<String>> reserved = new HashMap<>(); // 셀 → 오는 중이거나 들어 있는 차
        Set<String> agvBusy = new HashSet<>();
        Map<String, Integer> completedCount = new HashMap<>();

        for (PlanSim.Event e : events) {
            String at = String.format("t=%.0f %s %s", e.t, e.kind, e.vehicleId);
            switch (e.kind) {
                case "vehicle.released":
                    if (!agvBusy.add(e.agvId)) out.add(at + ": AGV " + e.agvId + "를 이미 쓰는 중에 또 배차");
                    if (agvBusy.size() > sc.agvCount) out.add(at + ": 동시 사용 AGV가 " + sc.agvCount + "대를 넘음");
                    break;
                case "agv.returnEnd":
                    agvBusy.remove(e.agvId);
                    break;
                case "agv.depart": {
                    if (!e.from.isEmpty() && !e.from.equals("IN")) {
                        occupant.remove(e.from);
                        Set<String> r = reserved.get(e.from);
                        if (r != null) r.remove(e.vehicleId);
                    }
                    Set<String> r = reserved.computeIfAbsent(e.to, c -> new HashSet<>());
                    r.add(e.vehicleId);
                    Scenario.CellDef def = cellById.get(e.to);
                    int cap = 1 + sc.bufferSize.getOrDefault(def == null ? "" : def.type, 0);
                    if (r.size() > cap) out.add(at + ": 셀 " + e.to + " 앞 점유 " + r.size() + "대가 용량 " + cap + "을 넘음");
                    break;
                }
                case "vehicle.setup":
                case "vehicle.cellIn": {
                    if (e.kind.equals("vehicle.cellIn") && e.vehicleId.equals(occupant.get(e.cellId))) break; // 셋업 뒤 작업 시작
                    String prev = occupant.put(e.cellId, e.vehicleId);
                    if (prev != null && !prev.equals(e.vehicleId)) out.add(at + ": 셀 " + e.cellId + "에 " + prev + "가 있는데 또 입장");
                    Scenario.CellDef def = cellById.get(e.cellId);
                    String model = modelOf.get(e.vehicleId);
                    if (def != null && model != null) visited.computeIfAbsent(e.vehicleId, k -> new ArrayList<>()).add(def.type);
                    break;
                }
                case "vehicle.completed": {
                    completedCount.merge(e.vehicleId, 1, Integer::sum);
                    // 마지막 공정 차는 agv.depart 없이 완료와 함께 셀을 떠난다.
                    occupant.values().removeIf(id -> id.equals(e.vehicleId));
                    for (Set<String> r : reserved.values()) r.remove(e.vehicleId);
                    break;
                }
                default:
                    break;
            }
        }
        // vehicle.setup 뒤 cellIn은 위에서 건너뛰므로 공정 방문은 셀 입장 1회당 1번 기록된다.
        for (Scenario.VehicleOrder v : sc.vehicles) {
            if (completedCount.getOrDefault(v.id, 0) != 1) out.add(v.id + ": 완료 " + completedCount.getOrDefault(v.id, 0) + "회(1회여야 함)");
            List<String> want = sc.processFlow.get(v.model);
            List<String> got = visited.getOrDefault(v.id, new ArrayList<>());
            if (!want.equals(got)) out.add(v.id + ": 공정 순서가 " + got + "이고 요구는 " + want);
        }
        return out;
    }
}
