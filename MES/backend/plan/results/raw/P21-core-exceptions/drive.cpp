// 코어 실험용 구동기. 실제 화면 대신 간단한 물리 모형(투입 하강 33초 간격, 셀 진입 24초)을 쓴다. Unreal 실행이 아니다.
#include "CoreMinimal.h"
#include "../A/Sim/CELLOSimCore.h"
#include "../A/Sim/CELLOSimLoader.h"
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
using namespace std;
static string S(const FString&f){return string(*f);}
int main(int c,char**v){ // dir map strategy mode(hold|local) entry jam(none|dep|fix) rule5(0|1) late
  string strat=v[3],mode=v[4]; double entry=atof(v[5]); string jam=v[6]; bool rule5=atoi(v[7]); bool late=atoi(v[8]); double fix=c>9?atof(v[9]):900; bool ev=c>10;
  FCELLOSimInput In; FString Err;
  string spec="{\"strategyId\":\""+strat+"\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{}"+(getenv("REQ")?string(",\"requiredOrderIds\":[\"")+getenv("REQ")+"\"]":string())+"}";
  if(!CELLOSimLoader::LoadFromDirectory(FString(v[1]),In,Err)||!CELLOSimLoader::ApplyOverrides(In,12,getenv("BUF")?atoi(getenv("BUF")):3,FString(v[2]),40.0,Err)||!CELLOSimLoader::SetStrategy(In,FString(spec.c_str()),Err)){printf("ERR %s\n",S(Err).c_str());return 1;}
  In.bExternalCompletion=true; In.bLocalWait=mode.find("local")==0; if(mode.find("+entry")!=string::npos)In.EntrySec=entry; bool flag=mode.find("flag")==0;
  FCELLOSimCore Core(In);
  string req=getenv("REQ")?getenv("REQ"):""; double reqEnd=0,idle=0; int idleN=0,vio=0; map<string,set<string>> q; map<string,string> occ; double blocked=0; map<string,double> bs; set<string> gone; string jcar;
  struct Phys{double at=-1;bool sent=false;double due=-1;}; map<string,Phys> mv,wk,rt;   // 물리 완료 시각
  map<string,double> ready;                 // 차가 실제로 셀 앞에 온 시각
  map<string,pair<string,double>> pendIn;   // 셀 진입을 기다리는 차: 셀, 작업시간+셋업
  map<string,double> su; map<string,string> jamWait; map<string,string> jamAgain; map<string,double> entered;
  double loadFree=-1e9; int next=0; double holdSec=0; int holds=0; bool was=false; double falseArr=0; double lastDone=0; int setups=0,tardy=0; double suSec=0; int jams=0; int cnt=0; double lost=0; double minSlack=1e18;
  map<string,double> inCore; map<string,double> longest;
  double maxHold=0,curHold=0,lastEvW=0; bool dead=false;
  double W=0;
  for(;W<200000&&!Core.IsSettled();W+=1){
    auto confirm=[&]{
      for(auto&[k,p]:mv) if(!p.sent){ bool phys=p.at>=0&&p.at<=W; bool r5=rule5&&!phys&&W>=p.due+5&&jamAgain.count(k); if(flag&&r5){Core.ReportBlocked(FString(k.c_str()));} else if(phys||r5){ if(Core.ConfirmArrival(FString(k.c_str()),W)){p.sent=true; if(!phys)falseArr++;} } }
      for(auto&[k,p]:wk) if(!p.sent&&p.at>=0&&p.at<=W) if(Core.ConfirmWorkDone(FString(k.c_str()),W)) p.sent=true;
      for(auto&[k,p]:rt) if(!p.sent&&p.at<=W) if(Core.ConfirmReturn(FString(k.c_str()),W)) p.sent=true;
    };
    if(!late)confirm();
    while(!Core.IsSettled()&&Core.GetTime()<=W){Core.Step(); if(Core.IsHolding())break;}
    if(late)confirm();
    if(Core.IsHolding()){holdSec++;curHold++;maxHold=max(maxHold,curHold);if(!was)holds++;was=true; if(W-lastEvW>20000){dead=true;break;}}else{was=false;curHold=0;}
    const auto&E=Core.GetEvents();
    for(;next<E.Num();++next){ const auto&e=E[next]; lastEvW=W; string k=S(e.Kind),car=S(e.VehicleId),cell=S(e.CellId),agv=S(e.AgvId);
      if(ev)printf("%.0f,%.0f,%s,%s,%s,%s,%.0f\n",W,e.Time,k.c_str(),car.c_str(),agv.c_str(),cell.c_str(),e.DurationSec);
      if(k=="agv.depart"){ double T=ceil(e.Distance/40-1e-4); double go=W; string fr=S(e.From);
        if(fr=="IN"){ if(!getenv("NOLOAD")){double st=max(W-(W<1?29:0),loadFree); go=max(W,st+29); loadFree=go+4;} }
        jamAgain.erase(car); mv[car]=Phys{go+T,false,e.Time+T}; ready[car]=go+T;
        ++cnt;
        if(jam=="req"&&jams<1&&fr.substr(0,4)=="TRIM"&&car.substr(0,req.size())==req){++jams;jcar=car;mv[car].at+=fix;ready[car]=mv[car].at;jamAgain[car]="";}
        if(jam=="lost"&&jams<1&&cnt>100&&fr.substr(0,4)=="TRIM"){++jams;jcar=car;mv[car].at=1e17;ready[car]=1e17;jamAgain[car]="";}
        if(fr=="TRIM-03"&&cell=="MRG-01"&&jam!="none"){ // 정체 주입
          if(jam=="fix"&&jams<3&&cnt>40*(jams+1)){++jams; mv[car].at+=fix; ready[car]=mv[car].at; jamAgain[car]="";}
          if(jam=="dep"&&jams<1&&cnt>100){ // MRG-02에 기다리는 차가 있으면 그 차가 셀에 들어갈 때까지 막힌다
            ++jams; jamWait[car]="MRG-02"; mv[car].at=-1; ready[car]=1e18; jamAgain[car]=""; }
        } }
      else if(k=="vehicle.setup"){su[car]=e.DurationSec;setups++;suSec+=e.DurationSec;pendIn[car]={cell,-1};if(!entered.count(car+cell))entered[car+cell]=W;}
      else if(k=="vehicle.cellIn"){ if(occ.count(cell))vio++; occ[cell]=car; q[cell].erase(car); if(ready[car]<1e16&&ready[car]>W){idle+=ready[car]-W; if(q[cell].size())idleN++;} if(!entered.count(car+cell))entered[car+cell]=W; double w0=entered[car+cell]; pendIn[car]={cell,e.DurationSec}; inCore[car]=e.Time;
        wk[car]=Phys{ready[car]>1e17?-1:max(w0,ready[car])+entry+su[car]+e.DurationSec,false,0}; if(ready[car]>1e17)wk[car].due=e.DurationSec+entry+su[car]; su[car]=0;
        for(auto it=jamWait.begin();it!=jamWait.end();){ if(it->second==cell){ string j=it->first; ready[j]=W+94; mv[j].at=W+94; if(wk.count(j)&&!wk[j].sent&&wk[j].at<0&&pendIn[j].first=="MRG-01") wk[j].at=W+94+wk[j].due; it=jamWait.erase(it);} else ++it; } }
      else if(k=="agv.arrive"){q[cell].insert(car); if(q[cell].size()>(getenv("BUF")?atoi(getenv("BUF")):3)+1)vio++;}
      else if(k=="vehicle.cellOut"){occ.erase(cell);}
      else if(k=="vehicle.blockStart")bs[car]=W; else if(k=="vehicle.blockEnd")blocked+=W-bs[car];
      else if(k=="agv.returnStart"){ rt[agv]=Phys{W+ceil(e.Distance/40-1e-4),false,0}; }
      else if(k=="vehicle.completed"){ lastDone=e.Time; gone.insert(car); if(req.size()&&car.substr(0,req.size())==req)reqEnd=max(reqEnd,e.Time); if(e.DueSec>=0){ if(e.MarginSec<0)tardy++; minSlack=min(minSlack,(double)e.MarginSec);} }
    }
  }
  printf("%s %s entry=%.0f jam=%s rule5=%d late=%d | %s 완료 %.0f 셋업 %d(%.0f분) 지연 %d 최소여유 %.0f | 멈춤 %d번 합 %.0f초 최장 %.0f | 도착오보 %.0f | 완료대수 %d 없는차기다린셀 %.0f초(뒤차있음 %d) 위반 %d 필수완료 %.0f 막힘 %.0f\n",strat.c_str(),mode.c_str(),entry,jam.c_str(),rule5,late,dead||!Core.IsSettled()?"교착":"정상",lastDone,setups,suSec/60,tardy,minSlack,holds,holdSec,maxHold,falseArr,(int)gone.size(),idle,idleN,vio,reqEnd,blocked);
}
