// 병목 계획(v0.5 MAKESPAN) 재사용 시험.
//  CELLO.Sim.PlanReuse  FactoryRun처럼 화면용 계산과 실행 코어가 계획을 함께 쓸 때, 한 번만 계산하고 사건은 따로 계산한 것과 같다.
//                       조건이 달라지면 앞의 계획을 쓰지 않는다.
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimExport.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimPlanReuseTest, "CELLO.Sim.PlanReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace CELLOSimPlanReuse
{
	bool Load(const TCHAR* StrategyId, const TCHAR* Params, FCELLOSimInput& Input, FString& Error)
	{
		const FString Json = FString::Printf(TEXT("{\"strategyId\":\"%s\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{%s}}"), StrategyId, Params);
		return CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/common_60")), Input, Error)
			&& CELLOSimLoader::SetStrategy(Input, Json, Error);
	}

	/** 기다리는 일을 예상 시각에 끝났다고 확인해 주며 끝까지 돌린다. */
	bool RunConfirmed(FCELLOSimCore& Sim)
	{
		for (int32 Guard = 0; Guard < 3000000 && !Sim.IsSettled(); ++Guard)
		{
			if (Sim.IsHolding())
			{
				for (const FCELLOSimCore::FInFlight& Item : Sim.GetInFlight())
				{
					if (!Item.bAwaiting)
					{
						continue;
					}
					if (Item.Kind == TEXT("move"))
					{
						Sim.ConfirmArrival(Item.VehicleId, Item.DueTime);
					}
					else if (Item.Kind == TEXT("work"))
					{
						Sim.ConfirmWorkDone(Item.VehicleId, Item.DueTime);
					}
					else
					{
						Sim.ConfirmReturn(Item.AgvId, Item.DueTime);
					}
				}
			}
			Sim.Step();
		}
		return Sim.IsSettled();
	}
}

bool FCELLOSimPlanReuseTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimPlanReuse::Load(TEXT("MAKESPAN"), TEXT(""), Input, Error))
	{
		AddError(Error);
		return false;
	}

	FCELLOSimBottleneckPlan::FMemo Memo;
	FCELLOSimCore Preview(Input, &Memo);
	const TSharedPtr<FCELLOSimBottleneckPlan> First = Memo.Plan;
	TestTrue(TEXT("60대 MAKESPAN은 병목 계획을 만든다"), First.IsValid());
	TestTrue(TEXT("화면용 계산이 끝남"), Preview.RunToEnd());

	// 실행 코어: 완료 확인만 켠 같은 입력
	Input.bExternalCompletion = true;
	FCELLOSimCore Reused(Input, &Memo), Fresh(Input);
	TestTrue(TEXT("같은 조건이면 계획을 다시 만들지 않음"), Memo.Plan == First);
	TestTrue(TEXT("재사용한 실행이 끝남"), CELLOSimPlanReuse::RunConfirmed(Reused));
	TestTrue(TEXT("따로 계산한 실행이 끝남"), CELLOSimPlanReuse::RunConfirmed(Fresh));
	TestEqual(TEXT("사건 수가 같음"), Reused.GetEvents().Num(), Fresh.GetEvents().Num());
	TestEqual(TEXT("사건 차이 없음"), CELLOSimExport::Compare(Fresh.GetEvents(), Reused.GetEvents()).Num(), 0);

	// 납기 하나, 파라미터 하나만 달라도 다시 만든다.
	FCELLOSimInput OtherDue = Input;
	OtherDue.Vehicles[0].DueSec += 60.0;
	FCELLOSimCore DueCore(OtherDue, &Memo);
	const TSharedPtr<FCELLOSimBottleneckPlan> Second = Memo.Plan;
	TestFalse(TEXT("납기가 다르면 다시 만듦"), Second == First);
	FCELLOSimInput OtherParam;
	if (!CELLOSimPlanReuse::Load(TEXT("MAKESPAN"), TEXT("\"planMarginSec\":0"), OtherParam, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore ParamCore(OtherParam, &Memo);
	TestFalse(TEXT("파라미터가 다르면 다시 만듦"), Memo.Plan == Second);

	// 계획을 쓰지 않는 전략은 건드리지 않는다.
	FCELLOSimInput Fifo;
	if (!CELLOSimPlanReuse::Load(TEXT("FIFO"), TEXT(""), Fifo, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimBottleneckPlan::FMemo Empty;
	FCELLOSimCore FifoCore(Fifo, &Empty);
	TestFalse(TEXT("FIFO는 계획을 만들지 않음"), Empty.bValid);
	return true;
}

#endif
