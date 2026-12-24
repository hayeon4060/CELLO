// FactoryRun과 같은 순서(화면용 계산 → 실행 코어)로 돌려 사건 전체를 해시로 낸다. -DNEW면 계획 재사용.
#include <chrono>
#include <cstring>
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimExport.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonWriter.h"
#include "CELLOSimCaseFiles.h"
#ifdef NEW
FCELLOSimBottleneckPlan::FMemo M;
#define MM ,&M
#else
#define MM
#endif
uint64_t H; void B(const void*p,size_t n){auto*c=(const unsigned char*)p;while(n--){H^=*c++;H*=1099511628211ull;}}
void S(const FString&s){B(s.S.data(),s.S.size()+1);} void D(double d){B(&d,8);}
uint64_t hash(const FCELLOSimCore&c){H=1469598103934665603ull;for(auto&e:c.GetEvents()){D(e.Time);S(e.Kind);S(e.VehicleId);S(e.CellId);S(e.AgvId);S(e.Rule);S(e.Route);D(e.Distance);S(e.From);S(e.To);S(e.FromModel);S(e.ToModel);D(e.DurationSec);D(e.DueSec);D(e.MarginSec);}return H;}
bool drive(FCELLOSimCore&s,bool late){int n=0;for(int g=0;g<3000000&&!s.IsSettled();g++){if(s.IsHolding())for(auto&i:s.GetInFlight()){if(!i.bAwaiting)continue;double a=i.DueTime+(late&&n++%3==0?120:0);if(i.Kind==TEXT("move"))s.ConfirmArrival(i.VehicleId,a);else if(i.Kind==TEXT("work"))s.ConfirmWorkDone(i.VehicleId,a);else s.ConfirmReturn(i.AgvId,a);}s.Step();}return s.IsSettled();}
double ms(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
void one(const char*tag,FCELLOSimInput in){in.bExternalCompletion=false;double t0=ms();FCELLOSimCore p(in MM);double t1=ms();bool a=p.RunToEnd();in.bExternalCompletion=true;double t2=ms();FCELLOSimCore e(in MM);double t3=ms();bool b=drive(e,false);FCELLOSimCore l(in MM);bool c=drive(l,true);
 printf("%s %d%d%d %d %016lx %016lx %016lx\n",tag,a,b,c,(int)e.GetEvents().Num(),hash(p),hash(e),hash(l));fprintf(stderr,"%s,%.1f,%.1f,%.1f\n",tag,t1-t0,t2-t1,t3-t2);}
int main(int c,char**v){int k=atoi(v[1]),n=atoi(v[2]);FString E;FString R=FPaths::ProjectDir();
 if(k<0){for(int r=0;r<n;r++)for(auto id:{"FIFO","MAKESPAN","SLACK","SETUP","BALANCE"}){FCELLOSimInput in;if(!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(R,"TestData/common_60"),in,E)||!CELLOSimLoader::SetStrategy(in,FString::Printf("{\"strategyId\":\"%s\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{}}",id),E)){printf("ERR %s\n",*E);return 1;}
#ifdef NEW
 M={};
#endif
 one(id,in);}return 0;}
 auto doc=CELLOSimCaseFiles::LoadAll();auto cond=doc->GetObjectField(TEXT("conditions"));int i=0;
 for(auto&V:doc->GetArrayField(TEXT("cases"))){if(i++%n!=k)continue;auto C=V->AsObject();FString tag=C->GetStringField(TEXT("tag")),sc=C->GetStringField(TEXT("scenario")),dir;
  for(FString b:{FPaths::Combine(R,"TestData"),FPaths::Combine(R,"../MES/backend/plan/testdata_unseen"),FPaths::Combine(R,"../MES/backend/plan/testdata_final")})if(IFileManager::Get().FileExists(*FPaths::Combine(b,sc,"workorder.json"))){dir=FPaths::Combine(b,sc);break;}
  FString spec;{auto w=TJsonWriterFactory<>::Create(&spec);FJsonSerializer::Serialize(C->GetObjectField(TEXT("spec")).ToSharedRef(),w);}
  FCELLOSimInput in;if(!CELLOSimLoader::LoadFromDirectory(dir,in,E)||!CELLOSimLoader::ApplyOverrides(in,12,3,FPaths::Combine(R,"TestData/map_hong_factoryrun"),40,E)||!CELLOSimLoader::SetStrategy(in,spec,E)){printf("ERR %s %s\n",*tag,*E);continue;}one(*tag,in);}}
