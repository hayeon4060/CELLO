// UNREAL/TestData/small/expected.md 와 비교한다.
#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimMulti.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimExport.h"
#include "../Sim/CELLOSimRoutes.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimMesCellCodesTest, "CELLO.Sim.MesCellCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimMesCellCodesTest::RunTest(const FString& Parameters)
{
	const FString Directory = FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/v2_due50_std"));
	FString Orders, Layout, Error;
	if (!FFileHelper::LoadFileToString(Orders, *FPaths::Combine(Directory, TEXT("workorder.json")))
		|| !FFileHelper::LoadFileToString(Layout, *FPaths::Combine(Directory, TEXT("layout.json"))))
	{
		AddError(TEXT("MES fixture files missing"));
		return false;
	}
	FCELLOSimInput Original, ShortCodes;
	if (!CELLOSimLoader::LoadFromDirectory(Directory, Original, Error))
	{
		AddError(Error);
		return false;
	}
	for (FString* Json : { &Orders, &Layout })
	{
		Json->ReplaceInline(TEXT("\"TRIM\""), TEXT("\"TR\""));
		Json->ReplaceInline(TEXT("\"MRG\""), TEXT("\"CM\""));
		Json->ReplaceInline(TEXT("\"FLEX\""), TEXT("\"FX\""));
		Json->ReplaceInline(TEXT("\"FINAL\""), TEXT("\"FN\""));
		Json->ReplaceInline(TEXT("\"INSP\""), TEXT("\"IN\""));
	}
	if (!CELLOSimLoader::LoadJson(Orders, Layout, TEXT("R-V2_DUE50_STD"), ShortCodes, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore A(Original), B(ShortCodes);
	TestTrue(TEXT("original completes"), A.RunToEnd());
	TestTrue(TEXT("short-code MES input completes"), B.RunToEnd());
	for (const FString& Difference : CELLOSimExport::Compare(A.GetEvents(), B.GetEvents()))
	{
		AddError(Difference);
	}
	FCELLOSimInput FixedRules = ShortCodes;
	FixedRules.CellRules = { TEXT("shortestWait"), TEXT("noSetup"), TEXT("nearest") };
	FCELLOSimInput ImplicitRules = FixedRules;
	ImplicitRules.CellRules.Reset();
	FCELLOSimCore Explicit(FixedRules), Implicit(ImplicitRules);
	TestTrue(TEXT("explicit MES v0.8 cell rules complete"), Explicit.RunToEnd());
	TestTrue(TEXT("MES v0.8 omitted cell rules complete"), Implicit.RunToEnd());
	for (const FString& Difference : CELLOSimExport::Compare(Explicit.GetEvents(), Implicit.GetEvents()))
	{
		AddError(Difference);
	}
	FCELLOSimInput Dedicated;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/v2_base8_dedicated")), Dedicated, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimInput MesDedicated = Dedicated;
	MesDedicated.CellRules[0] = TEXT("powertrainDedicated");
	FCELLOSimCore LegacyDedicated(Dedicated), CurrentDedicated(MesDedicated);
	TestTrue(TEXT("legacy dedicated completes"), LegacyDedicated.RunToEnd());
	TestTrue(TEXT("MES dedicated completes"), CurrentDedicated.RunToEnd());
	TArray<FCELLOSimEvent> NormalizedEvents = CurrentDedicated.GetEvents();
	for (FCELLOSimEvent& Event : NormalizedEvents)
	{
		if (Event.Rule == TEXT("powertrainDedicated")) Event.Rule = TEXT("dedicated");
	}
	for (const FString& Difference : CELLOSimExport::Compare(LegacyDedicated.GetEvents(), NormalizedEvents))
	{
		AddError(Difference);
	}
	return true;
}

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimRouteTest, "CELLO.Sim.Route",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// UNREAL/TestData/route/expected.md 와 비교한다.
bool FCELLOSimRouteTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/route")), Input, Error))
	{
		AddError(Error);
		return false;
	}

	FCELLOSimRoutes Routes;
	TestTrue(TEXT("길 표 읽기"), Routes.Build(Input.Points, Input.Edges, Error));

	auto Check = [this, &Routes](const TCHAR* From, const TCHAR* To, double ExpectedDistance, const TCHAR* ExpectedPath)
	{
		double Distance = 0.0;
		TArray<FString> Path;
		TestTrue(*FString::Printf(TEXT("%s -> %s 경로 있음"), From, To), Routes.Find(From, To, Distance, &Path));
		TestEqual(*FString::Printf(TEXT("%s -> %s 거리"), From, To), Distance, ExpectedDistance);
		TestEqual(*FString::Printf(TEXT("%s -> %s 경로"), From, To), FString::Join(Path, TEXT(">")), FString(ExpectedPath));
	};
	Check(TEXT("ENTRY"), TEXT("ARR-01"), 1500.0, TEXT("ENTRY>J1>ARR-01"));
	Check(TEXT("ENTRY"), TEXT("ARR-02"), 2200.0, TEXT("ENTRY>ARR-02"));
	Check(TEXT("ARR-01"), TEXT("ENTRY"), 1500.0, TEXT("ARR-01>J1>ENTRY"));
	Check(TEXT("ARR-02"), TEXT("ENTRY"), 2500.0, TEXT("ARR-02>J1>ENTRY"));
	Check(TEXT("ARR-01"), TEXT("ARR-02"), 2000.0, TEXT("ARR-01>J1>ARR-02"));

	double Unused = 0.0;
	TestFalse(TEXT("없는 지점은 갈 수 없음"), Routes.Find(TEXT("ENTRY"), TEXT("NOWHERE"), Unused));

	FCELLOSimCore Sim(Input);
	TestTrue(TEXT("모든 차 완료"), Sim.RunToEnd());

	auto At = [&Sim](const TCHAR* Kind, const TCHAR* Key, bool bAgv)
	{
		for (const FCELLOSimEvent& Event : Sim.GetEvents())
		{
			if (Event.Kind == Kind && (bAgv ? Event.AgvId : Event.VehicleId) == Key)
			{
				return Event.Time;
			}
		}
		return -1.0;
	};
	TestEqual(TEXT("V-0001 도착"), At(TEXT("agv.arrive"), TEXT("V-0001"), false), 10.0);
	TestEqual(TEXT("V-0001 완료"), At(TEXT("vehicle.completed"), TEXT("V-0001"), false), 110.0);
	TestEqual(TEXT("V-0002 도착"), At(TEXT("agv.arrive"), TEXT("V-0002"), false), 15.0);
	TestEqual(TEXT("V-0002 완료"), At(TEXT("vehicle.completed"), TEXT("V-0002"), false), 210.0);
	TestEqual(TEXT("AGV-01 복귀"), At(TEXT("agv.returnEnd"), TEXT("AGV-01"), true), 120.0);
	TestEqual(TEXT("AGV-02 복귀"), At(TEXT("agv.returnEnd"), TEXT("AGV-02"), true), 220.0);

	for (const FCELLOSimEvent& Event : Sim.GetEvents())
	{
		if (Event.Kind == TEXT("agv.depart") && Event.VehicleId == TEXT("V-0001"))
		{
			TestEqual(TEXT("V-0001 경로"), Event.Route, FString(TEXT("ENTRY>J1>ARR-01")));
			TestEqual(TEXT("V-0001 거리"), Event.Distance, 1500.0);
		}
	}

	// 갈 수 없는 길이 있으면 불러올 때 막는다.
	FCELLOSimInput Broken = Input;
	Broken.Edges.RemoveAll([](const FCELLOSimEdge& Edge) { return Edge.From == TEXT("ARR-02"); });
	FCELLOSimRoutes BrokenRoutes;
	TestTrue(TEXT("일방통행을 지워도 길 표 자체는 읽힘"), BrokenRoutes.Build(Broken.Points, Broken.Edges, Error));
	double Distance = 0.0;
	TestFalse(TEXT("ARR-02에서 나가는 길이 없으면 갈 수 없음"), BrokenRoutes.Find(TEXT("ARR-02"), TEXT("ENTRY"), Distance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimTrafficTest, "CELLO.Sim.Traffic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimTrafficTest::RunTest(const FString& Parameters)
{
	FCELLOSimTraffic Traffic;
	const TArray<double> Offsets = {0.0, 100.0, 200.0};
	TestEqual(TEXT("first trip leaves immediately"), Traffic.Reserve({TEXT("A"), TEXT("J"), TEXT("B")}, Offsets, 0, 20, 1, 2), 0.0);
	TestEqual(TEXT("crossing trip waits for junction clearance"), Traffic.Reserve({TEXT("C"), TEXT("J"), TEXT("D")}, Offsets, 0, 20, 1, 2), 2.0);
	TestEqual(TEXT("unrelated route stays available"), Traffic.Reserve({TEXT("E"), TEXT("F"), TEXT("G")}, Offsets, 0, 20, 1, 2), 0.0);
	TestTrue(TEXT("opposite trip waits for shared edges"), Traffic.Reserve({TEXT("B"), TEXT("J"), TEXT("A")}, Offsets, 0, 20, 1, 2) >= 12.0);

	for (const TCHAR* Scenario : {TEXT("route"), TEXT("mixmap"), TEXT("v2_due50_std")})
	{
		FCELLOSimInput Input;
		FString Error;
		if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Scenario), Input, Error))
		{
			AddError(Error);
			continue;
		}
		Input.bEnableTraffic = true;
		FCELLOSimCore Sim(Input);
		TestTrue(*FString::Printf(TEXT("%s settles including empty AGV returns"), Scenario), Sim.RunToEnd());
		TMap<FString, double> Waiting;
		int32 Completed = 0;
		int32 Released = 0;
		int32 Returned = 0;
		double WaitSec = 0.0;
		TMap<FString, TArray<TPair<double, double>>> TravelWindows;
		bool bCollisionFree = true;
		const double HalfClearance = Input.AgvClearanceCm / Input.AgvSpeedCmPerSec * 0.5;
		auto CheckWindow = [&TravelWindows, &bCollisionFree](const FString& Key, double Start, double End)
		{
			auto& Windows = TravelWindows.FindOrAdd(Key);
			for (const auto& Window : Windows)
			{
				if (Start < Window.Value - KINDA_SMALL_NUMBER && End > Window.Key + KINDA_SMALL_NUMBER)
				{
					bCollisionFree = false;
				}
			}
			Windows.Emplace(Start, End);
		};
		for (const FCELLOSimEvent& Event : Sim.GetEvents())
		{
			if (Event.Kind == TEXT("agv.blockStart"))
			{
				TestFalse(TEXT("one active wait per AGV"), Waiting.Contains(Event.AgvId));
				Waiting.Add(Event.AgvId, Event.Time);
			}
			else if (Event.Kind == TEXT("agv.blockEnd"))
			{
				const double* Start = Waiting.Find(Event.AgvId);
				if (TestNotNull(TEXT("wait has a start"), Start))
				{
					TestEqual(TEXT("recorded wait duration"), Event.DurationSec, Event.Time - *Start);
				}
				Waiting.Remove(Event.AgvId);
				WaitSec += Event.DurationSec;
			}
			else if (Event.Kind == TEXT("vehicle.completed"))
			{
				++Completed;
			}
			else if (Event.Kind == TEXT("vehicle.released"))
			{
				++Released;
			}
			else if (Event.Kind == TEXT("agv.returnEnd"))
			{
				++Returned;
			}
			else if ((Event.Kind == TEXT("agv.depart") || Event.Kind == TEXT("agv.returnStart")) && !Event.Route.IsEmpty())
			{
				TArray<FString> Path;
				Event.Route.ParseIntoArray(Path, TEXT(">"));
				const TArray<double> Distances = Sim.GetRouteOffsets(Path);
				const double Duration = FMath::CeilToDouble(Event.Distance / Input.AgvSpeedCmPerSec / Input.StepSec - KINDA_SMALL_NUMBER) * Input.StepSec;
				const double SecondsPerCm = Duration / Event.Distance;
				for (int32 I = 0; I < Path.Num(); ++I)
				{
					const double At = Event.Time + Distances[I] * SecondsPerCm;
					CheckWindow(TEXT("node:") + Path[I], At - HalfClearance, At + HalfClearance);
					if (I > 0)
					{
						const FString& A = Path[I - 1];
						const FString& B = Path[I];
						CheckWindow(TEXT("edge:") + (A < B ? A + TEXT("|") + B : B + TEXT("|") + A),
							Event.Time + Distances[I - 1] * SecondsPerCm - HalfClearance, At + HalfClearance);
					}
				}
			}
		}
		TestEqual(TEXT("all vehicles complete"), Completed, Input.Vehicles.Num());
		TestEqual(TEXT("one return per released vehicle"), Returned, Released);
		TestTrue(TEXT("all AGV waits end"), Waiting.IsEmpty());
		TestTrue(TEXT("traffic creates recorded delay"), WaitSec > 0.0);
		TestTrue(TEXT("departures never overlap shared route resources"), bCollisionFree);
		TestTrue(TEXT("traffic events exported"), CELLOSimExport::Write(
			FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/traffic_%s.json"), Scenario)), Scenario, Sim.GetEvents(), Error));
		UE_LOG(LogTemp, Display, TEXT("CELLO traffic %s: completed=%d, returned=%d, wait=%.0f s, end=%.0f s"), Scenario, Completed, Returned, WaitSec, Sim.GetTime());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExportTest, "CELLO.Sim.Export",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExportTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/small")), Input, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore Sim(Input);
	Sim.RunToEnd();

	// 쓰고 다시 읽으면 같아야 한다.
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Sim/export_test.json"));
	TestTrue(TEXT("파일 쓰기"), CELLOSimExport::Write(Path, TEXT("R-TEST-001"), Sim.GetEvents(), Error));
	TArray<FCELLOSimEvent> Loaded;
	TestTrue(TEXT("파일 읽기"), CELLOSimExport::Read(Path, Loaded, Error));
	TestEqual(TEXT("사건 수"), Loaded.Num(), Sim.GetEvents().Num());
	TestEqual(TEXT("같은 결과는 차이 없음"), CELLOSimExport::Compare(Sim.GetEvents(), Loaded).Num(), 0);

	// 같은 시각의 사건 순서가 달라도 같은 결과다.
	TArray<FCELLOSimEvent> Reversed = Loaded;
	Algo::Reverse(Reversed);
	TestEqual(TEXT("사건 순서만 다르면 차이 없음"), CELLOSimExport::Compare(Sim.GetEvents(), Reversed).Num(), 0);

	// 시각 하나가 1초 다르면 그 차가 잡혀야 한다.
	TArray<FCELLOSimEvent> Changed = Loaded;
	for (FCELLOSimEvent& Event : Changed)
	{
		if (Event.Kind == TEXT("vehicle.completed") && Event.VehicleId == TEXT("V-0003"))
		{
			Event.Time += 1.0;
		}
	}
	const TArray<FString> Diffs = CELLOSimExport::Compare(Sim.GetEvents(), Changed);
	TestEqual(TEXT("차이 개수"), Diffs.Num(), 1);
	TestTrue(TEXT("어느 차인지 알려줌"), Diffs.Num() == 1 && Diffs[0].StartsWith(TEXT("[V-0003]")));

	// 셀을 바꾸면 잡혀야 한다.
	Changed = Loaded;
	for (FCELLOSimEvent& Event : Changed)
	{
		if (Event.Kind == TEXT("vehicle.cellSelected") && Event.VehicleId == TEXT("V-0002"))
		{
			Event.CellId = TEXT("TRIM-99");
			break;
		}
	}
	TestTrue(TEXT("셀 선택이 달라진 차 발견"), CELLOSimExport::Compare(Sim.GetEvents(), Changed).Num() >= 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimBackendTest, "CELLO.Sim.Backend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 백엔드 계산 결과(Saved/Sim/plan_<시나리오>.json)와 언리얼 결과를 비교한다.
// 백엔드 결과는 MES/backend/plan 의 계산기가 만든다. 파일이 없는 시나리오는 건너뛴다.
bool FCELLOSimBackendTest::RunTest(const FString& Parameters)
{
	int32 Compared = 0;
	for (const TCHAR* Scenario : { TEXT("small"), TEXT("route"), TEXT("mix"), TEXT("mixmap"), TEXT("mixmap16"), TEXT("day100"), TEXT("sample_1_base"), TEXT("sample_2_mixed"), TEXT("sample_3_hev"), TEXT("sample_4_ev"), TEXT("sample_5_opts"), TEXT("compare_fifo"), TEXT("compare_power"), TEXT("compare_model"), TEXT("v2_verify3"), TEXT("v2_base8"), TEXT("v2_mixed8"), TEXT("v2_group5"), TEXT("v2_group10"), TEXT("v2_base8_power"), TEXT("v2_base8_model"), TEXT("v2_hev8"), TEXT("v2_ev8"), TEXT("v2_base8_dedicated"), TEXT("v2_hev8_dedicated"), TEXT("v2_due30"), TEXT("v2_due50"), TEXT("v2_due70"), TEXT("v2_due50_edf"), TEXT("v2_due50_model"), TEXT("v2_due50_hybrid"), TEXT("v2_due50_std") })
	{
		const FString PlanPath = FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/plan_%s.json"), Scenario));
		if (!FPaths::FileExists(PlanPath))
		{
			AddWarning(FString::Printf(TEXT("%s: 백엔드 결과 파일이 없어 건너뜀"), Scenario));
			continue;
		}

		FCELLOSimInput Input;
		FString Error;
		if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Scenario), Input, Error))
		{
			AddError(Error);
			continue;
		}
		FCELLOSimCore Sim(Input);
		Sim.RunToEnd();
		CELLOSimExport::Write(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/unreal_%s.json"), Scenario)), Scenario, Sim.GetEvents(), Error);

		TArray<FCELLOSimEvent> Plan;
		if (!CELLOSimExport::Read(PlanPath, Plan, Error))
		{
			AddError(Error);
			continue;
		}
		++Compared;
		const TArray<FString> Diffs = CELLOSimExport::Compare(Plan, Sim.GetEvents());
		for (const FString& Diff : Diffs)
		{
			AddError(FString::Printf(TEXT("%s: %s"), Scenario, *Diff));
		}
		UE_LOG(LogTemp, Display, TEXT("CELLO 비교 %s: 백엔드 사건 %d개, 언리얼 사건 %d개, 차이 %d건"), Scenario, Plan.Num(), Sim.GetEvents().Num(), Diffs.Num());
		const CELLOSimExport::FSummary Summary = CELLOSimExport::Summarize(Sim.GetEvents());
		if (Summary.WithDue > 0)
		{
			UE_LOG(LogTemp, Display, TEXT("CELLO 납기 %s: 완료 %d대, 납기 있는 차 %d대, 지연 %d대, 최소 여유 %.0f분"), Scenario, Summary.Completed, Summary.WithDue, Summary.Late, Summary.MinMarginSec / 60.0);
		}
	}
	TestTrue(TEXT("비교한 시나리오가 있음"), Compared > 0);
	return true;
}

#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimMultiTest, "CELLO.Sim.Multi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 4개 안을 한 시계로 함께 돌린 결과가 각각 따로 돌린 결과와 같은지 본다.
bool FCELLOSimMultiTest::RunTest(const FString& Parameters)
{
	const TCHAR* Plans[] = { TEXT("v2_due50"), TEXT("v2_due50_edf"), TEXT("v2_due50_model"), TEXT("v2_due50_hybrid") };
	FCELLOSimMulti Multi;
	TArray<TArray<FCELLOSimEvent>> Alone;
	for (const TCHAR* Plan : Plans)
	{
		FCELLOSimInput Input;
		FString Error;
		if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Plan), Input, Error))
		{
			AddError(Error);
			return false;
		}
		TestTrue(TEXT("공장 추가"), Multi.AddFactory(Plan, Input, Error) != INDEX_NONE);
		FCELLOSimCore Single(Input);
		Single.RunToEnd();
		Alone.Add(Single.GetEvents());
	}
	TestTrue(TEXT("모두 끝남"), Multi.RunToEnd());
	for (int32 Index = 0; Index < Multi.Num(); ++Index)
	{
		const TArray<FString> Diffs = CELLOSimExport::Compare(Alone[Index], Multi.Get(Index).GetEvents());
		for (const FString& Diff : Diffs)
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Multi.GetName(Index), *Diff));
		}
		const CELLOSimExport::FSummary Summary = CELLOSimExport::Summarize(Multi.Get(Index).GetEvents());
		UE_LOG(LogTemp, Display, TEXT("CELLO 동시 %s: 차이 %d건, 지연 %d대, 최소 여유 %.0f분, 마지막 완료 %.1f시간"), *Multi.GetName(Index), Diffs.Num(), Summary.Late, Summary.MinMarginSec / 60.0, Summary.EndTime / 3600.0);
	}
	return true;
}
