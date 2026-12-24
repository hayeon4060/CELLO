# CELLORunFeed.cpp를 엔진 없이 돌리는 시험용 대체 헤더
D=/tmp/w/fs; mkdir -p $D/{Containers,Subsystems,HAL,Misc,Modules,UObject,Engine}; cd $D
cat > Stub.h <<'H'
#pragma once
#include "CoreMinimal.h"
#include <functional>
#include <cstring>
#include <vector>
#include <map>
#ifndef UCLASS
#define UCLASS(...)
#endif
#ifndef GENERATED_BODY
#define GENERATED_BODY()
#endif
extern double GTime; extern std::string GCmd;
struct UObject{virtual ~UObject(){}}; struct UWorld; struct FSubsystemCollectionBase{};
struct UGameInstanceSubsystem:UObject{virtual bool ShouldCreateSubsystem(UObject*)const{return true;}virtual void Initialize(FSubsystemCollectionBase&){}virtual void Deinitialize(){}; using Super=UGameInstanceSubsystem;};
template<class...A>struct TMC{std::vector<std::pair<void*,std::function<void(A...)>>>L;template<class F>int AddWeakLambda(void*o,F f){L.push_back({o,f});return L.size();}void RemoveAll(void*o){std::erase_if(L,[&](auto&x){return x.first==o;});}void Remove(int){L.clear();}void Broadcast(A...a){auto c=L;for(auto&x:c)x.second(a...);}};
using FSimpleMulticastDelegate=TMC<>; using FDelegateHandle=int;
struct FTickerDelegate{std::function<bool(float)>f;template<class T>static FTickerDelegate CreateUObject(T*o,bool(T::*m)(float)){return {[=](float d){return (o->*m)(d);}};}};
struct FTSTicker{using FDelegateHandle=int;std::function<bool(float)>f;static FTSTicker&GetCoreTicker(){static FTSTicker t;return t;}int AddTicker(FTickerDelegate d){f=d.f;return 1;}void RemoveTicker(int){f=nullptr;}};
struct FPlatformTime{static double Seconds(){return GTime;}};
struct FCommandLine{static const char*Get(){return GCmd.c_str();}};
struct FParse{static bool Value(const char*c,const char*k,FString&o){std::string s=c;auto p=s.find(k);if(p==std::string::npos)return false;p+=strlen(k);auto e=s.find(' ',p);o=FString(s.substr(p,e==std::string::npos?e:e-p).c_str());return true;}};
struct FTCHARToUTF8{const char*p;int n;FTCHARToUTF8(const char*c):p(c),n(strlen(c)){}const char*Get()const{return p;}int Length()const{return n;}};
using uint8=unsigned char;
struct IWebSocket{TMC<>c;TMC<const FString&>e,m;TMC<int,const FString&,bool>cl;bool up=false,closed=false;std::string out;std::string url;
 auto&OnConnected(){return c;}auto&OnConnectionError(){return e;}auto&OnClosed(){return cl;}auto&OnMessage(){return m;}void Close(){closed=true;up=false;}bool IsConnected(){return up;}void Connect(){}void Send(const void*p,size_t n,bool){out.append((const char*)p,n);}};
extern std::vector<std::shared_ptr<IWebSocket>> GSock;
struct FWebSocketsModule{static FWebSocketsModule&Get(){static FWebSocketsModule m;return m;}TSharedPtr<IWebSocket>CreateWebSocket(const FString&u,const FString&){auto s=std::make_shared<IWebSocket>();s->url=*u;GSock.push_back(s);return TSharedPtr<IWebSocket>(s);}};
struct FModuleManager{template<class T>static T&LoadModuleChecked(const char*){return T::Get();}};
struct FCoreUObjectDelegates{static inline TMC<UWorld*>PostLoadMapWithWorld;};
H
for h in Containers/Ticker.h Subsystems/GameInstanceSubsystem.h CELLORunFeed.generated.h HAL/PlatformTime.h IWebSocket.h Misc/CommandLine.h Misc/Parse.h Modules/ModuleManager.h UObject/UObjectGlobals.h WebSocketsModule.h; do echo '#include "Stub.h"' > $h; done
cat > t.cpp <<'H'
#include "Stub.h"
#define private public
#include "Factory/CELLORunFeed.h"
double GTime=100;std::string GCmd;std::vector<std::shared_ptr<IWebSocket>>GSock;int bad=0,n=0,hits=0;
void ok(const char*w,bool b){n++;if(!b)bad++;printf("%s %s\n",b?"통과":"실패",w);}
void tick(double s){for(double e=GTime+s;GTime<e;){GTime+=0.1;auto f=FTSTicker::GetCoreTicker().f;if(f)f(0.1f);}}
int main(){UCELLORunFeed f;auto mk=[&](const char*c){GCmd=c;return f.ShouldCreateSubsystem(nullptr);};
 ok("실행 id를 주면 만들지 않음",!mk("-CELLOMesUrl=http://a:8080/api -CELLORunId=WAIT"));ok("poll이면 만들지 않음",!mk("-CELLOMesUrl=http://a:8080/api -CELLORunFeed=poll"));ok("서버 주소가 없으면 만들지 않음",!mk(""));ok("따라가기면 만듦",mk("-CELLOMesUrl=http://10.0.0.2:8080/api -x"));
 f.OnActiveChanged.AddWeakLambda(&f,[]{hits++;});FSubsystemCollectionBase c;f.Initialize(c);auto s=GSock.back();ok("주소 변환",s->url=="ws://10.0.0.2:8080/ws");
 s->up=true;s->c.Broadcast();ok("CONNECT에 unreal 표시와 신호",s->out.find("x-cello-client:unreal")!=std::string::npos&&s->out.find("heart-beat:3000,5000")!=std::string::npos&&s->out.back()==0);
 ok("CONNECTED 전에는 미연결",!f.IsConnected());s->out.clear();s->m.Broadcast(FString("CONNECTED\nversion:1.2\n\n"));ok("구독",f.IsConnected()&&s->out.find("/topic/runs/active")!=std::string::npos);ok("연결되면 한 번 확인",hits==1);
 s->out.clear();tick(0.15);ok("첫 신호를 바로 보냄",s->out=="\n");tick(1.2);ok("1초 뒤 한 번 더 확인",hits==2);
 for(int i=0;i<4;i++){tick(5);s->m.Broadcast(FString("\n"));}ok("신호가 오면 유지, 확인을 더 부르지 않음",f.IsConnected()&&hits==2&&GSock.size()==1);ok("3초마다 신호",s->out.size()>=6&&s->out.size()<=9);
 s->m.Broadcast(FString("MESSAGE\n\n{}"));s->m.Broadcast(FString("MESSAGE\n\n{}"));ok("알림마다 확인 요청",hits==4);
 GTime+=30;FCoreUObjectDelegates::PostLoadMapWithWorld.Broadcast(nullptr);tick(1);ok("레벨을 여는 시간은 무응답이 아님",f.IsConnected()&&GSock.size()==1);
 tick(12);ok("조용하면 끊김으로 봄",!f.IsConnected());tick(1.5);ok("다시 연결",GSock.size()==2&&s->closed);
 auto s2=GSock.back();s->cl.Broadcast(1006,FString("late"),false);s2->up=true;s2->c.Broadcast();int h=hits;s2->m.Broadcast(FString("CONNECTED\n\n"));ok("옛 연결의 늦은 닫힘 무시, 다시 구독하고 확인",f.IsConnected()&&hits==h+1&&s2->out.find("SUBSCRIBE")!=std::string::npos);
 s2->up=false;s2->cl.Broadcast(1006,FString("x"),false);ok("닫히면 바로 미연결(2초 확인으로)",!f.IsConnected());tick(1.2);ok("닫힘 뒤 재연결",GSock.size()==3);f.Deinitialize();printf("%d개 중 실패 %d\n",n,bad);return bad;}
H
g++ -std=c++20 -g -w -I$D -I/tmp/w/shim -I/tmp/w/swl2/UNREAL/Source/CELLO -I/tmp/w/swl2/UNREAL/Source/CELLO/Factory t.cpp /tmp/w/swl2/UNREAL/Source/CELLO/Factory/CELLORunFeed.cpp -o feed 2>&1 | grep -E "error" | head -20; ./feed
