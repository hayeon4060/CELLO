package cello.plan;
import java.nio.file.*;import java.util.*;import java.util.stream.*;
public class Probe{public static void main(String[] a)throws Exception{
 StrategyRunner.Options o=new StrategyRunner.Options();o.agvCount=12;o.bufferSize=3;o.mapDir=Paths.get(a[1]);o.agvSpeedCmPerSec=40;
 List<Path> ds;try(Stream<Path> s=Files.list(Paths.get(a[0]))){ds=s.sorted().collect(Collectors.toList());}
 for(Path d:ds)for(String st:new String[]{"FIFO","MAKESPAN","SETUP","SLACK","BALANCE"}){StrategyRunner.Result r=StrategyRunner.run(d,o,new StrategySpec(st,"0.5.0-draft"));
  System.out.println(d.getFileName()+"\t"+st+"\t"+r.violations.size()+"\t"+r.kpi.toJson());System.out.flush();}}}
