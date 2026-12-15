// UNREAL/TestData/small/expected.md 와 비교한다.
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimSmallTest, "CELLO.Sim.Small",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimSmallTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/small")), Input, Error))
	{
		AddError(Error);
		return false;
	}

	FCELLOSimCore Sim(Input);
	TestTrue(TEXT("모든 차 완료"), Sim.RunToEnd());

	auto Times = [&Sim](const TCHAR* Kind)
	{
		TMap<FString, double> Result;
		for (const FCELLOSimEvent& Event : Sim.GetEvents())
		{
			if (Event.Kind == Kind)
			{
				Result.Add(Event.VehicleId, Event.Time);
			}
		}
		return Result;
	};

	const double Released[] = { 0, 60, 120, 180, 660, 3360, 4980, 6240 };
	const double Completed[] = { 3300, 4920, 6180, 7440, 8700, 11220, 9960, 12480 };
	const TMap<FString, double> ReleasedTimes = Times(TEXT("vehicle.released"));
	const TMap<FString, double> CompletedTimes = Times(TEXT("vehicle.completed"));
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const FString Id = FString::Printf(TEXT("V-%04d"), Index + 1);
		TestEqual(*FString::Printf(TEXT("%s 투입"), *Id), ReleasedTimes.FindRef(Id), Released[Index]);
		TestEqual(*FString::Printf(TEXT("%s 완료"), *Id), CompletedTimes.FindRef(Id), Completed[Index]);
	}

	int32 Blocks = 0;
	TArray<double> Returns;
	for (const FCELLOSimEvent& Event : Sim.GetEvents())
	{
		Blocks += Event.Kind == TEXT("vehicle.blockStart") ? 1 : 0;
		if (Event.Kind == TEXT("agv.returnEnd"))
		{
			Returns.Add(Event.Time);
		}
	}
	TestEqual(TEXT("블로킹 횟수"), Blocks, 7);
	TestTrue(TEXT("빈 AGV 복귀 시각"), Returns == TArray<double>({ 3360, 4980, 6240, 7500, 8760, 10020, 11280, 12540 }));

	FCELLOSimCore Again(Input);
	Again.RunToEnd();
	TestEqual(TEXT("같은 입력이면 같은 사건 수"), Again.GetEvents().Num(), Sim.GetEvents().Num());
	return true;
}

#endif
