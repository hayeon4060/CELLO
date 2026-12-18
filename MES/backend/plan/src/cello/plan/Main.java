package cello.plan;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;

/** 사용법: java -cp out cello.plan.Main <시나리오 폴더> <결과 JSON> */
public final class Main {
    public static void main(String[] args) throws IOException {
        if (args.length != 2) {
            System.err.println("사용법: java -cp out cello.plan.Main <시나리오 폴더> <결과 JSON>");
            System.exit(2);
        }
        Scenario sc = Scenario.load(Paths.get(args[0]));
        PlanSim sim = new PlanSim(sc);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);

        StringBuilder b = new StringBuilder();
        b.append("{\n  \"runId\": ").append(Json.quote(sc.runId == null ? "" : sc.runId)).append(",\n  \"events\": [");
        boolean first = true;
        for (PlanSim.Event e : sim.events) {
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
        b.append("\n  ]\n}\n");

        Path out = Paths.get(args[1]);
        if (out.toAbsolutePath().getParent() != null) Files.createDirectories(out.toAbsolutePath().getParent());
        Files.write(out, b.toString().getBytes(StandardCharsets.UTF_8));
        System.out.println((ok ? "완료" : "시간 안에 끝나지 않음") + ": 사건 " + sim.events.size() + "개 -> " + out);
        if (!ok) System.exit(1);
    }

    private static void field(StringBuilder b, String name, String value) {
        if (!value.isEmpty()) b.append(", \"").append(name).append("\": ").append(Json.quote(value));
    }
}
