package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;

/** 데이터 점검용. 폴더마다 정한 전략을 v0.5로 돌려 위반과 KPI를 한 줄씩 쓴다. 인자: 결과 파일, 맵 폴더, 전략(쉼표), 사건 폴더(없으면 -), 주문서 폴더들. */
public class OrdersProbe {
	public static void main(String[] args) throws Exception {
		StrategyRunner.Options options = new StrategyRunner.Options();
		options.agvCount = 12;
		options.bufferSize = 3;
		options.agvSpeedCmPerSec = 40;
		options.mapDir = Paths.get(args[1]);
		StringBuilder out = new StringBuilder();
		for (String dir : Arrays.copyOfRange(args, 4, args.length)) {
			Path name = Paths.get(dir).getFileName();
			for (String strategy : args[2].split(",")) {
				StrategyRunner.Result r = StrategyRunner.run(Paths.get(dir), options, new StrategySpec(strategy, "0.5.0-draft"));
				out.append(name).append('\t').append(strategy).append('\t').append(r.violations.size()).append('\t').append(r.kpi.toJson()).append('\n');
				if (!args[3].equals("-")) {
					Files.write(Paths.get(args[3], name + "." + strategy + ".json"), r.eventsJson.getBytes("UTF-8"));
				}
			}
		}
		Files.write(Paths.get(args[0]), out.toString().getBytes("UTF-8"));
	}
}
