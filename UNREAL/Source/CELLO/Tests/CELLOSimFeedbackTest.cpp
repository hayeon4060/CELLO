// 코어 완료 확인(bExternalCompletion) 시험. 설계는 docs/12.
//  CELLO.Sim.Feedback.Hold       확인이 없으면 코어가 멈추고, 확인 전에는 도착 사건이 없다
//  CELLO.Sim.Feedback.ZeroDelay  지연 0이면 기존 51개 Java 비교 사례와 사건이 같다(정합 유지)
//  CELLO.Sim.Feedback.Delay      인위적 이동·복귀 지연과 AGV 정체: 전 차량 완료, 물리 제약, 후속 결정 변화, 선계산 KPI와의 차이
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimExport.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* Version = TEXT("0.3.0-draft");

	FString ScenarioDirectory(const FString& Name)
	{
		const FString PlanDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../MES/backend/plan")));
		for (const FString& Base : { FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData")), FPaths::Combine(PlanDir, TEXT("testdata_unseen")), FPaths::Combine(PlanDir, TEXT("testdata_final")) })
		{
			if (IFileManager::Get().FileExists(*FPaths::Combine(Base, Name, TEXT("workorder.json"))))
			{
				return FPaths::Combine(Base, Name);
			}
		}
		return FString();
	}

	/** 표준 조건(AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s)으로 시나리오와 전략을 읽는다. */
	bool LoadCase(const FString& Scenario, const FString& SpecJson, bool bExternal, FCELLOSimInput& Input, FString& Error)
	{
		const FString Directory = ScenarioDirectory(Scenario);
		if (Directory.IsEmpty())
		{
			Error = FString::Printf(TEXT("시나리오 %s 없음"), *Scenario);
			return false;
		}
		if (!CELLOSimLoader::LoadFromDirectory(Directory, Input, Error)
			|| !CELLOSimLoader::ApplyOverrides(Input, 12, 3, FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/map_hong_factoryrun")), 40.0, Error)
			|| !CELLOSimLoader::SetStrategy(Input, SpecJson, Error))
		{
			return false;
		}
		Input.bExternalCompletion = bExternal;
		return true;
	}

	FString Spec(const TCHAR* Id, const TCHAR* Params = TEXT(""))
	{
		return FString::Printf(TEXT("{\"strategyId\":\"%s\",\"ruleSetVersion\":\"%s\",\"params\":{%s}}"), Id, Version, Params);
	}

	struct FConfirmation
	{
		FString Kind;
		FString VehicleId;
		FString AgvId;
		double Due = 0.0;
		double Actual = 0.0;
	};

	/** 화면 대신 확인을 해 주는 시험용 구동기. Delay가 실제 시각 - 예상 시각(초)을 정한다. */
	bool RunDriven(const FCELLOSimInput& Input, TFunction<double(const FCELLOSimCore::FInFlight&)> Delay, FCELLOSimCore& Sim, TArray<FConfirmation>& Confirmed)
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
					const double Actual = Item.DueTime + FMath::Max(0.0, Delay(Item));
					const bool bOk = Item.Kind == TEXT("move") ? Sim.ConfirmArrival(Item.VehicleId, Actual)
						: Item.Kind == TEXT("work") ? Sim.ConfirmWorkDone(Item.VehicleId, Actual) : Sim.ConfirmReturn(Item.AgvId, Actual);
					if (!bOk)
					{
						return false;
					}
					Confirmed.Add({ Item.Kind, Item.VehicleId, Item.AgvId, Item.DueTime, Actual });
				}
			}
			Sim.Step();
		}
		return Sim.IsSettled();
	}

	/** 완료 대수와 셀 이중 점유를 확인한다. 위반 설명 목록. */
	TArray<FString> Check(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events)
	{
		TArray<FString> Out;
		TMap<FString, FString> Occupant;
		int32 Completed = 0;
		for (const FCELLOSimEvent& Event : Events)
		{
			if (Event.Kind == TEXT("vehicle.cellIn"))
			{
				if (const FString* Other = Occupant.Find(Event.CellId))
				{
					Out.Add(FString::Printf(TEXT("%s 이중 점유(%s, %s) t=%.0f"), *Event.CellId, **Other, *Event.VehicleId, Event.Time));
				}
				Occupant.Add(Event.CellId, Event.VehicleId);
			}
			else if (Event.Kind == TEXT("vehicle.cellOut"))
			{
				Occupant.Remove(Event.CellId);
			}
			else if (Event.Kind == TEXT("vehicle.completed"))
			{
				++Completed;
			}
		}
		if (Completed != Input.Vehicles.Num())
		{
			Out.Add(FString::Printf(TEXT("미완료 %d/%d"), Completed, Input.Vehicles.Num()));
		}
		return Out;
	}

	/** 차량별로 처음 뽑힌 셀 순서(공정별). 결정이 달라졌는지 비교하는 데 쓴다. */
	TMap<FString, FString> CellChoices(const TArray<FCELLOSimEvent>& Events)
	{
		TMap<FString, FString> Out;
		TMap<FString, int32> Count;
		for (const FCELLOSimEvent& Event : Events)
		{
			if (Event.Kind == TEXT("vehicle.cellSelected"))
			{
				Out.Add(FString::Printf(TEXT("%s#%d"), *Event.VehicleId, Count.FindOrAdd(Event.VehicleId)++), Event.CellId);
			}
		}
		return Out;
	}

	int32 CountDifferent(const TMap<FString, FString>& A, const TMap<FString, FString>& B)
	{
		int32 Count = 0;
		for (const TPair<FString, FString>& Pair : A)
		{
			const FString* Other = B.Find(Pair.Key);
			Count += (!Other || *Other != Pair.Value) ? 1 : 0;
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimFeedbackHoldTest, "CELLO.Sim.Feedback.Hold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimFeedbackHoldTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!LoadCase(TEXT("v2_verify3"), Spec(TEXT("SLACK")), true, Input, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore Sim(Input);
	// 확인을 하지 않으면 첫 이동 시각에서 멈춘다.
	for (int32 I = 0; I < 200000 && !Sim.IsHolding(); ++I)
	{
		Sim.Step();
	}
	TestTrue(TEXT("확인을 기다리며 멈춤"), Sim.IsHolding());
	const double HoldTime = Sim.GetTime();
	for (int32 I = 0; I < 50; ++I)
	{
		Sim.Step();
	}
	TestEqual(TEXT("멈춘 동안 시간이 가지 않음"), Sim.GetTime(), HoldTime);
	TestFalse(TEXT("확인 전에는 도착 사건이 없음"), Sim.GetEvents().ContainsByPredicate([](const FCELLOSimEvent& E) { return E.Kind == TEXT("agv.arrive"); }));
	TestFalse(TEXT("RunToEnd는 확인 없이 끝나지 않음"), Sim.RunToEnd());

	const TArray<FCELLOSimCore::FInFlight> Flight = Sim.GetInFlight();
	const FCELLOSimCore::FInFlight* Waiting = Flight.FindByPredicate([](const FCELLOSimCore::FInFlight& F) { return F.bAwaiting; });
	if (!TestNotNull(TEXT("기다리는 이동이 있음"), Waiting))
	{
		return false;
	}
	TestEqual(TEXT("기다리는 일은 이동"), Waiting->Kind, FString(TEXT("move")));
	const FString Vehicle = Waiting->VehicleId;
	TestFalse(TEXT("없는 차량 확인은 거부"), Sim.ConfirmArrival(TEXT("V-NONE"), 1.0));
	// 예상보다 300초 늦게 도착했다고 알린다. 그동안 코어는 계속 진행하고, 도착 사건은 그 시각 이후에 난다.
	const double Actual = Waiting->DueTime + 300.0;
	TestTrue(TEXT("확인 받음"), Sim.ConfirmArrival(Vehicle, Actual));
	TestFalse(TEXT("같은 이동을 두 번 확인할 수 없음"), Sim.ConfirmArrival(Vehicle, Actual));
	for (int32 I = 0; I < 200000 && !Sim.GetEvents().ContainsByPredicate([&Vehicle](const FCELLOSimEvent& E) { return E.Kind == TEXT("agv.arrive") && E.VehicleId == Vehicle; }); ++I)
	{
		if (Sim.IsHolding())
		{
			for (const FCELLOSimCore::FInFlight& Item : Sim.GetInFlight())
			{
				if (Item.bAwaiting && Item.Kind == TEXT("move"))
				{
					Sim.ConfirmArrival(Item.VehicleId, Item.DueTime);
				}
				else if (Item.bAwaiting && Item.Kind == TEXT("work"))
				{
					Sim.ConfirmWorkDone(Item.VehicleId, Item.DueTime);
				}
				else if (Item.bAwaiting)
				{
					Sim.ConfirmReturn(Item.AgvId, Item.DueTime);
				}
			}
		}
		Sim.Step();
	}
	const FCELLOSimEvent* Arrive = Sim.GetEvents().FindByPredicate([&Vehicle](const FCELLOSimEvent& E) { return E.Kind == TEXT("agv.arrive") && E.VehicleId == Vehicle; });
	if (TestNotNull(TEXT("지연된 도착 사건이 남"), Arrive))
	{
		TestTrue(TEXT("도착 사건 시각이 실제 시각 이후"), Arrive->Time >= Actual);
	}

	// 작업 시간: cellIn 사건에 작업 시간(초)이 실려 있고 표준 작업 시간과 같다.
	const FCELLOSimEvent* CellIn = Sim.GetEvents().FindByPredicate([](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.cellIn"); });
	if (!CellIn)
	{
		// 첫 도착을 확인해 주며 첫 작업 시작까지 진행한다.
		for (int32 I = 0; I < 400000 && !CellIn; ++I)
		{
			if (Sim.IsHolding())
			{
				for (const FCELLOSimCore::FInFlight& Item : Sim.GetInFlight())
				{
					if (Item.bAwaiting && Item.Kind == TEXT("move")) { Sim.ConfirmArrival(Item.VehicleId, Item.DueTime); }
					else if (Item.bAwaiting && Item.Kind == TEXT("work")) { Sim.ConfirmWorkDone(Item.VehicleId, Item.DueTime); }
					else if (Item.bAwaiting) { Sim.ConfirmReturn(Item.AgvId, Item.DueTime); }
				}
			}
			Sim.Step();
			CellIn = Sim.GetEvents().FindByPredicate([](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.cellIn"); });
		}
	}
	if (TestNotNull(TEXT("cellIn 사건이 있음"), CellIn))
	{
		TestTrue(TEXT("cellIn에 작업 시간(초)이 실림"), CellIn->DurationSec > 0.0);
	}

	// 작업 완료 확인: 작업 끝 시각에서 멈추고, 늦게 확인하면 cellOut이 그 시각 이후에 난다.
	FCELLOSimInput Input2;
	if (!LoadCase(TEXT("v2_verify3"), Spec(TEXT("FIFO")), true, Input2, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore Work(Input2);
	FString WorkVehicle;
	double WorkActual = 0.0;
	for (int32 I = 0; I < 600000 && WorkVehicle.IsEmpty(); ++I)
	{
		if (Work.IsHolding())
		{
			for (const FCELLOSimCore::FInFlight& Item : Work.GetInFlight())
			{
				if (!Item.bAwaiting) { continue; }
				if (Item.Kind == TEXT("work") && WorkVehicle.IsEmpty())
				{
					WorkVehicle = Item.VehicleId;
					WorkActual = Item.DueTime + 240.0;
					TestFalse(TEXT("확인 전에는 cellOut이 없음"), Work.GetEvents().ContainsByPredicate([&WorkVehicle](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.cellOut") && E.VehicleId == WorkVehicle; }));
					TestTrue(TEXT("작업 완료 확인"), Work.ConfirmWorkDone(Item.VehicleId, WorkActual));
					TestFalse(TEXT("같은 작업을 두 번 확인할 수 없음"), Work.ConfirmWorkDone(Item.VehicleId, WorkActual));
				}
				else if (Item.Kind == TEXT("move")) { Work.ConfirmArrival(Item.VehicleId, Item.DueTime); }
				else if (Item.Kind == TEXT("return")) { Work.ConfirmReturn(Item.AgvId, Item.DueTime); }
			}
		}
		Work.Step();
	}
	TestFalse(TEXT("확인할 작업이 있었음"), WorkVehicle.IsEmpty());
	for (int32 I = 0; I < 600000 && !Work.GetEvents().ContainsByPredicate([&WorkVehicle](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.cellOut") && E.VehicleId == WorkVehicle; }); ++I)
	{
		if (Work.IsHolding())
		{
			for (const FCELLOSimCore::FInFlight& Item : Work.GetInFlight())
			{
				if (!Item.bAwaiting) { continue; }
				if (Item.Kind == TEXT("move")) { Work.ConfirmArrival(Item.VehicleId, Item.DueTime); }
				else if (Item.Kind == TEXT("work")) { Work.ConfirmWorkDone(Item.VehicleId, Item.DueTime); }
				else { Work.ConfirmReturn(Item.AgvId, Item.DueTime); }
			}
		}
		Work.Step();
	}
	const FCELLOSimEvent* Out = Work.GetEvents().FindByPredicate([&WorkVehicle](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.cellOut") && E.VehicleId == WorkVehicle; });
	if (TestNotNull(TEXT("지연된 cellOut이 남"), Out))
	{
		TestTrue(TEXT("cellOut 시각이 실제 작업 끝 이후"), Out->Time >= WorkActual);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimFeedbackZeroDelayTest, "CELLO.Sim.Feedback.ZeroDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimFeedbackZeroDelayTest::RunTest(const FString& Parameters)
{
	const FString CasesPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../MES/backend/plan/testvectors/strategy_cases.json")));
	FString Text;
	TSharedPtr<FJsonObject> Doc;
	if (!FFileHelper::LoadFileToString(Text, *CasesPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc))
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	int32 Compared = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Tag = Case->GetStringField(TEXT("tag"));
		FString SpecJson;
		{
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&SpecJson);
			FJsonSerializer::Serialize(Case->GetObjectField(TEXT("spec")).ToSharedRef(), Writer);
		}
		FCELLOSimInput Input;
		FString Error;
		if (!LoadCase(Case->GetStringField(TEXT("scenario")), SpecJson, true, Input, Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Error));
			continue;
		}
		FCELLOSimCore Sim(Input);
		TArray<FConfirmation> Confirmed;
		if (!RunDriven(Input, [](const FCELLOSimCore::FInFlight&) { return 0.0; }, Sim, Confirmed))
		{
			AddError(FString::Printf(TEXT("%s: 끝나지 않음"), *Tag));
			continue;
		}
		TArray<FCELLOSimEvent> Plan;
		const FString PlanPath = FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/plan_%s.json"), *Tag));
		if (!CELLOSimExport::Read(PlanPath, Plan, Error))
		{
			AddWarning(FString::Printf(TEXT("%s: Java 결과 없음, 건너뜀"), *Tag));
			continue;
		}
		++Compared;
		const TArray<FString> Diffs = CELLOSimExport::Compare(Plan, Sim.GetEvents());
		for (int32 I = 0; I < Diffs.Num() && I < 3; ++I)
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Diffs[I]));
		}
	}
	UE_LOG(LogTemp, Display, TEXT("CELLO 피드백 지연 0: Java와 비교 %d개"), Compared);
	TestTrue(TEXT("비교한 사례가 있음"), Compared > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimFeedbackDelayTest, "CELLO.Sim.Feedback.Delay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimFeedbackDelayTest::RunTest(const FString& Parameters)
{
	struct FStrategyCase { const TCHAR* Name; FString Json; };
	const TArray<FStrategyCase> Strategies = {
		{ TEXT("FIFO"), Spec(TEXT("FIFO")) },
		{ TEXT("MAKESPAN"), Spec(TEXT("MAKESPAN"), TEXT("\"bnSetup\":1,\"priority\":1")) },
		{ TEXT("SLACK"), Spec(TEXT("SLACK"), TEXT("\"priority\":1,\"accept\":0,\"urgentFirst\":0")) },
		{ TEXT("SETUP"), Spec(TEXT("SETUP"), TEXT("\"campaignMax\":40,\"switchBy\":1,\"acceptSame\":0,\"guardSlackSec\":3600,\"cellTolSec\":1200")) },
	};
	// 시나리오: 납기가 있는 것(지연 대수를 볼 수 있다)과 차종이 섞인 것.
	const TArray<FString> Scenarios = { TEXT("v2_due50"), TEXT("v2_verify3") };

	int32 DecisionChanged = 0, Runs = 0;
	for (const FString& Scenario : Scenarios)
	{
		for (const FStrategyCase& Strategy : Strategies)
		{
			FCELLOSimInput Base;
			FString Error;
			if (!LoadCase(Scenario, Strategy.Json, true, Base, Error))
			{
				AddError(Error);
				continue;
			}
			// 기준: 지연 없이 확정된 실행(= 사전 계산한 기대 결과).
			FCELLOSimCore Plain(Base);
			TArray<FConfirmation> NoConfirm;
			if (!RunDriven(Base, [](const FCELLOSimCore::FInFlight&) { return 0.0; }, Plain, NoConfirm))
			{
				AddError(FString::Printf(TEXT("%s/%s: 기준 실행이 끝나지 않음"), *Scenario, Strategy.Name));
				continue;
			}
			const CELLOSimExport::FSummary Expected = CELLOSimExport::Summarize(Plain.GetEvents());

			// 지연 A: 차량 번호가 3의 배수인 이동은 120초, 모든 복귀는 60초 늦다.
			int32 MoveIndex = 0;
			auto DelayA = [&MoveIndex](const FCELLOSimCore::FInFlight& Item)
			{
				return Item.Kind == TEXT("move") ? ((MoveIndex++ % 3) == 0 ? 120.0 : 0.0) : Item.Kind == TEXT("work") ? 0.0 : 60.0;
			};
			// 지연 B(정체): 1~3번 AGV는 두 번째 시간(3600~7200초)에 나가는 이동이 모두 900초 늦다.
			auto DelayB = [](const FCELLOSimCore::FInFlight& Item)
			{
				const bool bJam = Item.AgvId == TEXT("AGV-01") || Item.AgvId == TEXT("AGV-02") || Item.AgvId == TEXT("AGV-03");
				return (bJam && Item.DueTime >= 3600.0 && Item.DueTime <= 7200.0) ? 900.0 : 0.0;
			};

			// 지연 C(작업지연): 4번째 작업마다 180초 늦게 끝난다(팔 동작 지연).
			int32 WorkIndex = 0;
			auto DelayC = [&WorkIndex](const FCELLOSimCore::FInFlight& Item)
			{
				return Item.Kind == TEXT("work") ? ((WorkIndex++ % 4) == 0 ? 180.0 : 0.0) : 0.0;
			};
			const TArray<TPair<const TCHAR*, TFunction<double(const FCELLOSimCore::FInFlight&)>>> Delays = {
				{ TEXT("이동지연"), DelayA }, { TEXT("AGV정체"), DelayB }, { TEXT("작업지연"), DelayC } };
			for (const auto& Delay : Delays)
			{
				MoveIndex = 0;
				WorkIndex = 0;
				FCELLOSimInput Input = Base;
				FCELLOSimCore Sim(Input);
				TArray<FConfirmation> Confirmed;
				if (!RunDriven(Input, Delay.Value, Sim, Confirmed))
				{
					AddError(FString::Printf(TEXT("%s/%s/%s: 끝나지 않음"), *Scenario, Strategy.Name, Delay.Key));
					continue;
				}
				++Runs;
				for (const FString& Violation : Check(Input, Sim.GetEvents()))
				{
					AddError(FString::Printf(TEXT("%s/%s/%s: %s"), *Scenario, Strategy.Name, Delay.Key, *Violation));
				}
				// 불변식: 도착 사건(agv.arrive)은 확인된 실제 도착 시각보다 이르면 안 된다. 차량별로 확인 순서와 사건 순서가 같다.
				TMap<FString, TArray<double>> ActualByVehicle;
				int32 Late = 0;
				for (const FConfirmation& C : Confirmed)
				{
					if (C.Kind == TEXT("move"))
					{
						ActualByVehicle.FindOrAdd(C.VehicleId).Add(C.Actual);
						Late += C.Actual > C.Due ? 1 : 0;
					}
				}
				TMap<FString, int32> Seen;
				for (const FCELLOSimEvent& Event : Sim.GetEvents())
				{
					if (Event.Kind != TEXT("agv.arrive"))
					{
						continue;
					}
					const TArray<double>* Actuals = ActualByVehicle.Find(Event.VehicleId);
					const int32 Nth = Seen.FindOrAdd(Event.VehicleId)++;
					if (!Actuals || !Actuals->IsValidIndex(Nth))
					{
						AddError(FString::Printf(TEXT("%s/%s/%s: %s의 도착 사건에 확인이 없음"), *Scenario, Strategy.Name, Delay.Key, *Event.VehicleId));
						break;
					}
					if (Event.Time + 1e-6 < (*Actuals)[Nth])
					{
						AddError(FString::Printf(TEXT("%s/%s/%s: %s 도착 사건(t=%.0f)이 실제 도착(%.0f)보다 이름"), *Scenario, Strategy.Name, Delay.Key, *Event.VehicleId, Event.Time, (*Actuals)[Nth]));
						break;
					}
				}
				// 불변식: cellOut 사건은 확인된 실제 작업 끝 시각보다 이르면 안 된다.
				TMap<FString, TArray<double>> WorkActual;
				for (const FConfirmation& C : Confirmed)
				{
					if (C.Kind == TEXT("work"))
					{
						WorkActual.FindOrAdd(C.VehicleId).Add(C.Actual);
					}
				}
				TMap<FString, int32> OutSeen;
				for (const FCELLOSimEvent& Event : Sim.GetEvents())
				{
					if (Event.Kind != TEXT("vehicle.cellOut"))
					{
						continue;
					}
					const TArray<double>* Actuals = WorkActual.Find(Event.VehicleId);
					const int32 Nth = OutSeen.FindOrAdd(Event.VehicleId)++;
					if (!Actuals || !Actuals->IsValidIndex(Nth) || Event.Time + 1e-6 < (*Actuals)[Nth])
					{
						AddError(FString::Printf(TEXT("%s/%s/%s: %s cellOut이 확인된 작업 끝보다 이르거나 확인이 없음"), *Scenario, Strategy.Name, Delay.Key, *Event.VehicleId));
						break;
					}
				}
				const CELLOSimExport::FSummary Actual = CELLOSimExport::Summarize(Sim.GetEvents());
				const int32 Changed = CountDifferent(CellChoices(Plain.GetEvents()), CellChoices(Sim.GetEvents()));
				DecisionChanged += Changed > 0 ? 1 : 0;
				// 주의: 지연이 전체 완료를 오히려 앞당길 수 있다(목록 스케줄링의 이상 현상). 그래서 완료 시각의 증감은 단정하지 않고 기록만 한다.
				UE_LOG(LogTemp, Display, TEXT("CELLO 지연 %s %s %s: 늦은 이동 %d건, 완료 %.2fh -> %.2fh (%+.0f분), 납기 지연 %d -> %d대, 셀 선택이 달라진 건 %d개"),
					*Scenario, Strategy.Name, Delay.Key, Late, Expected.EndTime / 3600.0, Actual.EndTime / 3600.0, (Actual.EndTime - Expected.EndTime) / 60.0, Expected.Late, Actual.Late, Changed);
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("CELLO 지연 시험: %d회 실행, 후속 결정이 달라진 실행 %d회"), Runs, DecisionChanged);
	TestTrue(TEXT("실행했음"), Runs > 0);
	TestTrue(TEXT("지연이 있으면 후속 셀 선택이 달라지는 실행이 있음"), DecisionChanged > 0);
	return true;
}

#endif
