package cello.plan;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** 시나리오 폴더(workorder.json, layout.json, 선택: points.csv·edges.csv)를 읽은 입력. */
final class Scenario {
    static final class VehicleOrder {
        String id;
        /** 생산 주문 ID. 필수 주문 지정에 쓴다. 없으면 빈 문자열. */
        String orderId = "";
        String model;
        int seq;
        double releaseAt;
        /** 납기. 시작 시각부터 지난 초. 없으면 -1. */
        double dueSec = -1;
        /** 작업지시의 셀 유형별 표준 작업시간(초). 비어 있으면 차종과 옵션으로 계산한다. */
        Map<String, Double> stdSec = new HashMap<>();
        List<String> options = new ArrayList<>();
    }

    static final class ModelDef {
        String powertrain;
        Map<String, Double> workSec = new HashMap<>();
    }

    /** 쓰지 않는 값은 -1. */
    static final class SetupRule {
        double samePowertrain = -1;
        double otherPowertrain = -1;
        double modelChange = -1;
    }

    static final class CellDef {
        String id;
        String type;
    }

    String runId;
    double stepSec;
    int agvCount;
    List<String> cellRules = new ArrayList<>();
    Map<String, Integer> bufferSize = new HashMap<>();
    List<VehicleOrder> vehicles = new ArrayList<>();
    List<CellDef> cells = new ArrayList<>();
    Map<String, List<String>> processFlow = new HashMap<>();
    Map<String, Double> workTime = new HashMap<>();
    Map<String, Double> setupTime = new HashMap<>();
    /** 차종 표가 있으면 workTime, setupTime 대신 쓴다. 값은 분을 초로 바꾼 것. */
    Map<String, ModelDef> models = new HashMap<>();
    Map<String, Map<String, Double>> optionAddSec = new HashMap<>();
    Map<String, SetupRule> setupRules = new HashMap<>();
    double travelTimeSec;
    /** null이면 고정 이동 시간을 쓴다. */
    Routes routes;
    double agvSpeedCmPerSec;
    String entryPoint;
    Map<String, String> cellPoint = new HashMap<>();

    static Scenario load(Path dir) throws IOException {
        String orderText = read(dir.resolve("workorder.json"));
        String layoutText = read(dir.resolve("layout.json"));
        Map<String, Object> layout = Json.object(Json.parse(layoutText));
        // layout.json의 "map"은 TestData 아래 폴더 이름. 없으면 시나리오 폴더.
        Path mapDir = layout.containsKey("map") ? dir.toAbsolutePath().getParent().resolve((String) layout.get("map")) : dir;
        return parse(orderText, layoutText, mapDir);
    }

    /**
     * MES가 주는 work-orders / layout JSON 문자열에서 시나리오를 만든다(docs/06 §4). 파일이 필요 없다.
     * @param mapDir 길 표(points.csv, edges.csv)가 있는 폴더. 없으면 null(그러면 길 표 없이 계산한다).
     */
    static Scenario parse(String orderText, String layoutText, Path mapDir) {
        Map<String, Object> order = Json.object(Json.parse(orderText));
        Map<String, Object> layout = Json.object(Json.parse(layoutText));
        Scenario sc = new Scenario();
        sc.runId = (String) order.get("runId");
        sc.stepSec = num(order.get("stepSec"));
        sc.agvCount = (int) num(order.get("agvCount"));
        double pct = num(Json.object(order.get("variation")).get("workTimePct"));
        if (pct != 0.0) throw new IllegalArgumentException("workTimePct가 0이 아닌 시나리오는 아직 계산하지 않습니다 (난수 흐름을 맞추지 않음)");
        Object rules = order.get("cellRules");
        if (rules != null) for (Object r : Json.array(rules)) sc.cellRules.add((String) r);
        if (sc.cellRules.isEmpty()) {
            sc.cellRules.addAll(List.of("shortestWait", "noSetup", "nearest"));
        }
        for (Map.Entry<String, Object> e : Json.object(order.get("bufferSize")).entrySet()) sc.bufferSize.put(e.getKey(), (int) num(e.getValue()));
        for (Object o : Json.array(order.get("vehicles"))) {
            Map<String, Object> m = Json.object(o);
            VehicleOrder v = new VehicleOrder();
            v.id = (String) m.get("vehicleId");
            v.model = (String) m.get("model");
            if (m.containsKey("orderId")) v.orderId = (String) m.get("orderId");
            v.seq = (int) num(m.get("releaseSeq"));
            v.releaseAt = num(m.get("releaseAt"));
            if (m.containsKey("dueAt") && order.containsKey("startAt")) {
                java.time.OffsetDateTime start = java.time.OffsetDateTime.parse((String) order.get("startAt"));
                java.time.OffsetDateTime due = java.time.OffsetDateTime.parse((String) m.get("dueAt"));
                v.dueSec = java.time.Duration.between(start, due).getSeconds();
            }
            if (m.containsKey("stdSec")) for (Map.Entry<String, Object> e : Json.object(m.get("stdSec")).entrySet()) v.stdSec.put(e.getKey(), num(e.getValue()));
            if (m.containsKey("options")) for (Object opt : Json.array(m.get("options"))) v.options.add((String) opt);
            sc.vehicles.add(v);
        }
        sc.vehicles.sort((a, b) -> Integer.compare(a.seq, b.seq));

        for (Object o : Json.array(layout.get("cells"))) {
            Map<String, Object> m = Json.object(o);
            CellDef c = new CellDef();
            c.id = (String) m.get("cellId");
            c.type = (String) m.get("type");
            sc.cells.add(c);
        }
        sc.cells.sort((a, b) -> a.id.compareToIgnoreCase(b.id));
        for (Map.Entry<String, Object> e : Json.object(layout.get("processFlow")).entrySet()) {
            List<String> flow = new ArrayList<>();
            for (Object s : Json.array(e.getValue())) flow.add((String) s);
            sc.processFlow.put(e.getKey(), flow);
        }
        if (layout.containsKey("models")) {
            for (Map.Entry<String, Object> e : Json.object(layout.get("models")).entrySet()) {
                Map<String, Object> m = Json.object(e.getValue());
                ModelDef def = new ModelDef();
                def.powertrain = (String) m.get("powertrain");
                for (Map.Entry<String, Object> w : Json.object(m.get("workMin")).entrySet()) def.workSec.put(w.getKey(), num(w.getValue()) * 60.0);
                sc.models.put(e.getKey(), def);
            }
            if (layout.containsKey("optionAddMin")) {
                for (Map.Entry<String, Object> e : Json.object(layout.get("optionAddMin")).entrySet()) {
                    Map<String, Double> add = new HashMap<>();
                    for (Map.Entry<String, Object> p : Json.object(e.getValue()).entrySet()) add.put(p.getKey(), num(p.getValue()) * 60.0);
                    sc.optionAddSec.put(e.getKey(), add);
                }
            }
            for (Map.Entry<String, Object> e : Json.object(layout.get("setupRules")).entrySet()) {
                Map<String, Object> m = Json.object(e.getValue());
                SetupRule r = new SetupRule();
                if (m.containsKey("samePowertrain")) r.samePowertrain = num(m.get("samePowertrain")) * 60.0;
                if (m.containsKey("otherPowertrain")) r.otherPowertrain = num(m.get("otherPowertrain")) * 60.0;
                if (m.containsKey("modelChange")) r.modelChange = num(m.get("modelChange")) * 60.0;
                sc.setupRules.put(e.getKey(), r);
            }
        } else {
            for (Map.Entry<String, Object> e : Json.object(layout.get("workTimeSec")).entrySet()) sc.workTime.put(e.getKey(), num(e.getValue()));
            for (Map.Entry<String, Object> e : Json.object(layout.get("setupTimeSec")).entrySet()) sc.setupTime.put(e.getKey(), num(e.getValue()));
        }
        sc.travelTimeSec = num(layout.get("travelTimeSec"));

        if (mapDir != null && Files.exists(mapDir.resolve("points.csv"))) {
            sc.agvSpeedCmPerSec = num(layout.get("agvSpeedCmPerSec"));
            if (sc.agvSpeedCmPerSec <= 0) throw new IllegalArgumentException("agvSpeedCmPerSec는 0보다 커야 합니다");
            try {
                sc.loadMap(mapDir);
            } catch (IOException e) {
                throw new java.io.UncheckedIOException(e);
            }
        }
        if (sc.stepSec <= 0 || sc.agvCount <= 0 || sc.vehicles.isEmpty()) throw new IllegalArgumentException("stepSec, agvCount, vehicles 값을 확인하세요");
        return sc;
    }

    /** 실험용 조건 덮어쓰기: AGV 대수, 셀 앞 버퍼 칸 수(모든 종류), 길 표와 속도. 값이 null/0이면 그대로 둔다. */
    void override(Integer agv, Integer buffer, Path mapDir, double speedCmPerSec) throws IOException {
        if (agv != null && agv > 0) agvCount = agv;
        if (buffer != null && buffer >= 0) for (String k : new ArrayList<>(bufferSize.keySet())) bufferSize.put(k, buffer);
        if (mapDir != null) {
            agvSpeedCmPerSec = speedCmPerSec > 0 ? speedCmPerSec : 40.0;
            loadMap(mapDir);
        }
    }

    private void loadMap(Path dir) throws IOException {
        Map<String, double[]> xy = new LinkedHashMap<>();
        Map<String, String> pointType = new HashMap<>();
        for (String[] row : csv(dir.resolve("points.csv"), 5)) {
            String id = row[0];
            String type = row[1].toUpperCase();
            xy.put(id, new double[] {Double.parseDouble(row[3]), Double.parseDouble(row[4])});
            pointType.put(id, type);
            if (type.equals("INBOUND") && entryPoint == null) entryPoint = id;
            else if (type.equals("CELL")) cellPoint.put(row[2], id);
        }
        routes = new Routes(xy.keySet());
        for (String[] row : csv(dir.resolve("edges.csv"), 3)) {
            double d = Double.parseDouble(row[2]);
            double[] a = xy.get(row[0]);
            double[] b = xy.get(row[1]);
            if (a == null || b == null) throw new IllegalArgumentException("길 표에 없는 지점: " + row[0] + " -> " + row[1]);
            double straight = Math.hypot(a[0] - b[0], a[1] - b[1]);
            if (d <= 0 || d < straight - 1.0) throw new IllegalArgumentException("길 거리가 직선거리보다 짧습니다: " + row[0] + " -> " + row[1]);
            routes.addEdge(row[0], row[1], d);
        }
        if (entryPoint == null) throw new IllegalArgumentException("INBOUND 지점이 없습니다");
    }

    private static List<String[]> csv(Path path, int minColumns) throws IOException {
        List<String[]> rows = new ArrayList<>();
        List<String> lines = Files.readAllLines(path, StandardCharsets.UTF_8);
        for (int k = 1; k < lines.size(); k++) {
            if (lines.get(k).trim().isEmpty()) continue;
            String[] cols = lines.get(k).split(",", -1);
            for (int c = 0; c < cols.length; c++) cols[c] = cols[c].trim();
            if (cols.length < minColumns) throw new IllegalArgumentException(path.getFileName() + " 열이 부족합니다: " + lines.get(k));
            rows.add(cols);
        }
        return rows;
    }

    private static String read(Path p) throws IOException {
        return new String(Files.readAllBytes(p), StandardCharsets.UTF_8);
    }

    static double num(Object o) {
        return ((Number) o).doubleValue();
    }

    /** 차량 하나의 공정별 표준 작업시간(셋업·이동·대기 제외). PlanSim의 workTime과 같은 식이다. */
    double standardWork(VehicleOrder v, String type) {
        Double std = v.stdSec.get(type);
        if (std != null) return std;
        if (models.isEmpty()) return workTime.getOrDefault(type, 0.0);
        double seconds = models.get(v.model).workSec.getOrDefault(type, 0.0);
        for (String option : v.options) {
            seconds += optionAddSec.getOrDefault(option, java.util.Collections.emptyMap()).getOrDefault(type, 0.0);
        }
        return seconds;
    }
}
