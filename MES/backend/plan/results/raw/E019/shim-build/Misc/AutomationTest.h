#pragma once
#include "CoreMinimal.h"
struct EAutomationTestFlags{enum{EditorContext=1,EngineFilter=2,ProductFilter=4};};
struct FAutomationTestBase{std::string N;int E=0,W=0,C=0;static std::vector<FAutomationTestBase*>&All(){static std::vector<FAutomationTestBase*> a;return a;}FAutomationTestBase(const char*n):N(n){All().push_back(this);}virtual bool RunTest(const FString&)=0;
 void AddError(const FString&s){E++;printf("ERROR %s: %s\n",N.c_str(),*s);}void AddWarning(const FString&s){W++;printf("WARN %s\n",*s);}void AddInfo(const FString&s){printf("INFO %s\n",*s);}
 bool TestTrue(const FString&w,bool b){C++;if(!b)AddError(w);return b;}bool TestFalse(const FString&w,bool b){return TestTrue(w,!b);}template<class P>bool TestNotNull(const FString&w,P p){return TestTrue(w,p!=nullptr);}bool TestEqual(const FString&w,double a,double b,double t){return TestTrue(w,std::abs(a-b)<=t);}template<class A,class B>bool TestEqual(const FString&w,const A&a,const B&b){return TestTrue(w,a==b);}};
#define IMPLEMENT_SIMPLE_AUTOMATION_TEST(T,P,F) struct T:FAutomationTestBase{T():FAutomationTestBase(P){}bool RunTest(const FString&Parameters)override;};static T T##Inst;
