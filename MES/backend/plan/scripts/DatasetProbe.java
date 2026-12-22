package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;

/** 데이터 점검용. 폴더마다 FIFO와 v0.5 MAKESPAN을 돌려 위반과 KPI를 한 줄씩 쓴다. 인자: 결과 파일, 맵 폴더, 주문서 폴더들. */
public class DatasetProbe {
	public static void main(String[] args) throws Exception {
		StrategyRunner.Options options = new StrategyRunner.Options();
		options.agvCount = 12;
		options.bufferSize = 3;
		options.agvSpeedCmPerSec = 40;
		options.mapDir = Paths.get(args[1]);
		StringBuilder out = new StringBuilder();
		for (String dir : Arrays.copyOfRange(args, 2, args.length)) {
			for (String strategy : new String[] { "FIFO", "MAKESPAN" }) {
				StrategyRunner.Result r = StrategyRunner.run(Paths.get(dir), options, new StrategySpec(strategy, "0.5.0-draft"));
				Path name = Paths.get(dir).getFileName();
				out.append(name).append('\t').append(strategy).append('\t').append(r.violations.size()).append('\t').append(r.kpi.toJson()).append('\n');
			}
		}
		Files.write(Paths.get(args[0]), out.toString().getBytes("UTF-8"));
	}
}
