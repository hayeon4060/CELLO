// A4 통합 검증. 규칙 정합(KPI 포함), 동적 실행(지연·정체·버퍼·통지 이상), 전략별 예상 대비 실행 KPI 비교.
//  CELLO.Sim.Kpi         지연 0: Java 예상 KPI와 Unreal 실행 KPI가 필드마다 같다(51개 사례)
//  CELLO.Sim.A4.Compare  전략 x 시나리오 x 지연 유형: 예상(Java, 지연 없음) 대비 실행(Unreal, 완료 통지 반영) KPI를 CSV로 남긴다
//  CELLO.Sim.A4.Buffer   버퍼 부족(1, 2칸)과 복합 지연에서도 전 차량 완료·제약 유지
//  CELLO.Sim.A4.Required 필수 주문 납기 위험: 지연이 필수 주문 지연에 주는 영향
// 지연은 시험용으로 주입한 값이다. 실제 FactoryRun 지연이 아니다(docs/13, docs/16 참고).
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
#include "../Sim/CELLOSimKpi.h"
#include "Dom/JsonValue.h"
#include "CELLOSimCaseFiles.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	using FDelayFn = TFunction<double(const FCELLOSimCore::FInFlight&)>;

	FString A4ScenarioDirectory(const FString& Name)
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

	bool LoadCase(const FString& Scenario, const FString& SpecJson, int32 Buffer, bool bExternal, FCELLOSimInput& Input, FString& Error)
	{
		const FString Directory = A4ScenarioDirectory(Scenario);
		if (Directory.IsEmpty())
		{
			Error = FString::Printf(TEXT("시나리오 %s 없음"), *Scenario);
			return false;
		}
		if (!CELLOSimLoader::LoadFromDirectory(Directory, Input, Error)
			|| !CELLOSimLoader::ApplyOverrides(Input, 12, Buffer, FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/map_hong_factoryrun")), 40.0, Error)
			|| !CELLOSimLoader::SetStrategy(Input, SpecJson, Error))
		{
			return false;
		}
		Input.bExternalCompletion = bExternal;
		return true;
	}

	FString SpecToString(const TSharedPtr<FJsonObject>& Spec)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Spec.ToSharedRef(), Writer);
		return Out;
	}

	/** 화면 대신 완료 통지를 해 주는 구동기. 같은 시각에 여러 통지가 몰려도 한 번에 처리한다. */
	bool RunDriven(FCELLOSimCore& Sim, const FDelayFn& Delay)
	{
		for (int32 Guard = 0; Guard < 4000000 && !Sim.IsSettled(); ++Guard)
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
					if (Item.Kind == TEXT("move")) { Sim.ConfirmArrival(Item.VehicleId, Actual); }
					else if (Item.Kind == TEXT("work")) { Sim.ConfirmWorkDone(Item.VehicleId, Actual); }
					else { Sim.ConfirmReturn(Item.AgvId, Actual); }
				}
			}
			Sim.Step();
		}
		return Sim.IsSettled();
	}

	/** 지연 유형. 호출마다 새 상태로 만든다. */
	FDelayFn MakeProfile(const FString& Name)
	{
		TSharedRef<int32> MoveCount = MakeShared<int32>(0);
		TSharedRef<int32> WorkCount = MakeShared<int32>(0);
		const bool bMove = Name == TEXT("move") || Name == TEXT("combo");
		const bool bJam = Name == TEXT("jam") || Name == TEXT("combo");
		const bool bWork = Name == TEXT("work") || Name == TEXT("combo");
		return [=](const FCELLOSimCore::FInFlight& Item)
		{
			double D = 0.0;
			if (Item.Kind == TEXT("move"))
			{
				// 이동지연: 3대 중 1대 +120초. 정체: AGV-01~03이 3600~7200초 구간에 출발하는 이동 +900초.
				D += (bMove && ((*MoveCount)++ % 3) == 0) ? 120.0 : 0.0;
				const bool bJamAgv = Item.AgvId == TEXT("AGV-01") || Item.AgvId == TEXT("AGV-02") || Item.AgvId == TEXT("AGV-03");
				D += (bJam && bJamAgv && Item.DueTime >= 3600.0 && Item.DueTime <= 7200.0) ? 900.0 : 0.0;
			}
			else if (Item.Kind == TEXT("work"))
			{
				D += (bWork && ((*WorkCount)++ % 4) == 0) ? 180.0 : 0.0;
			}
			else
			{
				D += bMove ? 60.0 : 0.0;
			}
			return D;
		};
	}

	TArray<FString> A4Check(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events)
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

	TSharedPtr<FJsonObject> ReadJson(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Obj;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Obj);
		}
		return Obj;
	}

	TSharedPtr<FJsonObject> LoadCases()
	{
		return ReadJson(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../MES/backend/plan/testvectors/strategy_cases.json"))));
	}

	/** 필수 주문 차량의 지연(초). 완료 사건과 입력의 orderId로 구한다. */
	void RequiredTardiness(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events, int32& OutLate, double& OutTardiness)
	{
		OutLate = 0;
		OutTardiness = 0.0;
		TSet<FString> Vehicles;
		for (const FCELLOSimVehicleOrder& Order : Input.Vehicles)
		{
			if (!Order.OrderId.IsEmpty() && Input.Strategy.RequiredOrderIds.Contains(Order.OrderId))
			{
				Vehicles.Add(Order.VehicleId);
			}
		}
		for (const FCELLOSimEvent& Event : Events)
		{
			if (Event.Kind == TEXT("vehicle.completed") && Vehicles.Contains(Event.VehicleId) && Event.DueSec >= 0.0 && Event.MarginSec < 0.0)
			{
				++OutLate;
				OutTardiness += -Event.MarginSec;
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimKpiTest, "CELLO.Sim.Kpi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimKpiTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = CELLOSimCaseFiles::LoadAll();
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	int32 Compared = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Tag = Case->GetStringField(TEXT("tag"));
		const TSharedPtr<FJsonObject> Expected = ReadJson(FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/%s.kpi.json"), *Tag)));
		FCELLOSimInput Input;
		FString Error;
		if (!Expected.IsValid() || !LoadCase(Case->GetStringField(TEXT("scenario")), SpecToString(Case->GetObjectField(TEXT("spec"))), 3, false, Input, Error))
		{
			AddWarning(FString::Printf(TEXT("%s: 입력 또는 Java KPI 없음, 건너뜀 %s"), *Tag, *Error));
			continue;
		}
		FCELLOSimCore Sim(Input);
		if (!Sim.RunToEnd())
		{
			AddError(FString::Printf(TEXT("%s: 끝나지 않음"), *Tag));
			continue;
		}
		++Compared;
		const FCELLOSimKpi K = CELLOSimKpi::Compute(Input, Sim.GetEvents());
		TSharedPtr<FJsonObject> Mine;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(K.ToJson()), Mine);
		for (const TCHAR* Field : { TEXT("vehicles"), TEXT("completed"), TEXT("makespanSec"), TEXT("minSlackSec"), TEXT("meanSlackSec"), TEXT("onTimeRate"), TEXT("lateCount"),
			TEXT("totalTardinessSec"), TEXT("setupTotalSec"), TEXT("setupCount"), TEXT("completedWithin16h"), TEXT("cellUtilStdevPct"), TEXT("cellUtilSpreadPct"), TEXT("bottleneckWorkPerCellSec") })
		{
			const bool bExpectedNull = !Expected->HasTypedField<EJson::Number>(Field);
			const bool bMineNull = !Mine->HasTypedField<EJson::Number>(Field);
			if (bExpectedNull != bMineNull)
			{
				AddError(FString::Printf(TEXT("%s: %s null 여부가 다름"), *Tag, Field));
			}
			else if (!bExpectedNull)
			{
				const double A = Expected->GetNumberField(Field);
				const double B = Mine->GetNumberField(Field);
				if (FMath::Abs(A - B) > 1e-6 * FMath::Max(1.0, FMath::Abs(A)))
				{
					AddError(FString::Printf(TEXT("%s: %s Java %.9g, Unreal %.9g"), *Tag, Field, A, B));
				}
			}
		}
		if (Expected->GetStringField(TEXT("bottleneckType")) != K.BottleneckType)
		{
			AddError(FString::Printf(TEXT("%s: 병목 종류 Java %s, Unreal %s"), *Tag, *Expected->GetStringField(TEXT("bottleneckType")), *K.BottleneckType));
		}
	}
	UE_LOG(LogTemp, Display, TEXT("CELLO KPI 정합: %d개 사례를 Java KPI와 비교"), Compared);
	TestTrue(TEXT("비교한 사례가 있음"), Compared > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimA4CompareTest, "CELLO.Sim.A4.Compare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimA4CompareTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = LoadCases();
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	FString Csv = TEXT("tag,scenario,strategy,profile,exp_makespan,act_makespan,exp_late,act_late,exp_tardiness,act_tardiness,exp_minSlack,act_minSlack,exp_setupSec,act_setupSec,exp_utilSpread,act_utilSpread,decisions_changed\n");
	int32 Runs = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TSharedPtr<FJsonObject> SpecObj = Case->GetObjectField(TEXT("spec"));
		if (SpecObj->HasField(TEXT("requiredOrderIds")) && SpecObj->GetArrayField(TEXT("requiredOrderIds")).Num() > 0)
		{
			continue; // 필수 주문 사례는 A4.Required에서 본다
		}
		const FString Tag = Case->GetStringField(TEXT("tag"));
		const FString SpecJson = SpecToString(SpecObj);
		FCELLOSimInput Base;
		FString Error;
		if (!LoadCase(Case->GetStringField(TEXT("scenario")), SpecJson, 3, true, Base, Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Error));
			continue;
		}
		// 예상: 지연 없이 확정한 실행. 지연 0에서는 Java 예상 KPI와 같다(CELLO.Sim.Kpi).
		FCELLOSimCore Plain(Base);
		if (!RunDriven(Plain, MakeProfile(TEXT("none"))))
		{
			AddError(FString::Printf(TEXT("%s: 기준 실행이 끝나지 않음"), *Tag));
			continue;
		}
		const FCELLOSimKpi Expected = CELLOSimKpi::Compute(Base, Plain.GetEvents());
		TMap<FString, FString> BaseChoice;
		for (const FCELLOSimEvent& E : Plain.GetEvents())
		{
			if (E.Kind == TEXT("vehicle.cellSelected"))
			{
				BaseChoice.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, BaseChoice.Num()), E.CellId);
			}
		}
		for (const TCHAR* Profile : { TEXT("none"), TEXT("move"), TEXT("jam"), TEXT("work"), TEXT("combo") })
		{
			FCELLOSimInput Input = Base;
			FCELLOSimCore Sim(Input);
			if (!RunDriven(Sim, MakeProfile(Profile)))
			{
				AddError(FString::Printf(TEXT("%s/%s: 끝나지 않음"), *Tag, Profile));
				continue;
			}
			++Runs;
			for (const FString& V : A4Check(Input, Sim.GetEvents()))
			{
				AddError(FString::Printf(TEXT("%s/%s: %s"), *Tag, Profile, *V));
			}
			const FCELLOSimKpi Actual = CELLOSimKpi::Compute(Input, Sim.GetEvents());
			if (FString(Profile) == TEXT("none") && (Actual.MakespanSec != Expected.MakespanSec || Actual.LateCount != Expected.LateCount))
			{
				AddError(FString::Printf(TEXT("%s: 지연 없음인데 예상과 실행이 다름"), *Tag));
			}
			// 결정이 달라진 정도: 같은 차량·같은 순번에서 고른 셀이 다른 개수
			TMap<FString, int32> Seen;
			int32 Changed = 0, Index = 0;
			TMap<FString, FString> Choice;
			for (const FCELLOSimEvent& E : Sim.GetEvents())
			{
				if (E.Kind == TEXT("vehicle.cellSelected"))
				{
					Choice.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, Index++), E.CellId);
				}
			}
			// 차량별 순번으로 맞추기 위해 차량 안에서 다시 센다
			TMap<FString, FString> A, B;
			TMap<FString, int32> CountA, CountB;
			for (const FCELLOSimEvent& E : Plain.GetEvents()) { if (E.Kind == TEXT("vehicle.cellSelected")) { A.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, CountA.FindOrAdd(E.VehicleId)++), E.CellId); } }
			for (const FCELLOSimEvent& E : Sim.GetEvents()) { if (E.Kind == TEXT("vehicle.cellSelected")) { B.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, CountB.FindOrAdd(E.VehicleId)++), E.CellId); } }
			for (const TPair<FString, FString>& P : A) { const FString* O = B.Find(P.Key); Changed += (!O || *O != P.Value) ? 1 : 0; }
			auto Slack = [](const FCELLOSimKpi& K) { return K.bHasDue ? FString::Printf(TEXT("%.0f"), K.MinSlackSec) : FString(TEXT("")); };
			Csv += FString::Printf(TEXT("%s,%s,%s,%s,%.0f,%.0f,%d,%d,%.0f,%.0f,%s,%s,%.0f,%.0f,%.3f,%.3f,%d\n"), *Tag, *Case->GetStringField(TEXT("scenario")), *SpecObj->GetStringField(TEXT("strategyId")), Profile,
				Expected.MakespanSec, Actual.MakespanSec, Expected.LateCount, Actual.LateCount, Expected.TotalTardinessSec, Actual.TotalTardinessSec, *Slack(Expected), *Slack(Actual),
				Expected.SetupTotalSec, Actual.SetupTotalSec, Expected.CellUtilSpreadPct, Actual.CellUtilSpreadPct, Changed);
		}
	}
	FFileHelper::SaveStringToFile(Csv, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Sim/a4_compare.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTemp, Display, TEXT("CELLO A4 비교: %d회 실행, Saved/Sim/a4_compare.csv"), Runs);
	TestTrue(TEXT("실행했음"), Runs > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimA4CompareV04Test, "CELLO.Sim.A4.CompareV04",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimA4CompareV04Test::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = ReadJson(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../MES/backend/plan/testvectors/strategy_cases_v0.4.json"))));
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	FString Csv = TEXT("tag,scenario,strategy,profile,exp_makespan,act_makespan,exp_late,act_late,exp_tardiness,act_tardiness,exp_minSlack,act_minSlack,exp_setupSec,act_setupSec,exp_utilSpread,act_utilSpread,decisions_changed\n");
	int32 Runs = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TSharedPtr<FJsonObject> SpecObj = Case->GetObjectField(TEXT("spec"));
		if (SpecObj->HasField(TEXT("requiredOrderIds")) && SpecObj->GetArrayField(TEXT("requiredOrderIds")).Num() > 0)
		{
			continue; // 필수 주문 사례는 A4.Required에서 본다
		}
		const FString Tag = Case->GetStringField(TEXT("tag"));
		const FString SpecJson = SpecToString(SpecObj);
		FCELLOSimInput Base;
		FString Error;
		if (!LoadCase(Case->GetStringField(TEXT("scenario")), SpecJson, 3, true, Base, Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Error));
			continue;
		}
		// 예상: 지연 없이 확정한 실행. 지연 0에서는 Java 예상 KPI와 같다(CELLO.Sim.Kpi).
		FCELLOSimCore Plain(Base);
		if (!RunDriven(Plain, MakeProfile(TEXT("none"))))
		{
			AddError(FString::Printf(TEXT("%s: 기준 실행이 끝나지 않음"), *Tag));
			continue;
		}
		const FCELLOSimKpi Expected = CELLOSimKpi::Compute(Base, Plain.GetEvents());
		TMap<FString, FString> BaseChoice;
		for (const FCELLOSimEvent& E : Plain.GetEvents())
		{
			if (E.Kind == TEXT("vehicle.cellSelected"))
			{
				BaseChoice.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, BaseChoice.Num()), E.CellId);
			}
		}
		for (const TCHAR* Profile : { TEXT("none"), TEXT("move"), TEXT("jam"), TEXT("work"), TEXT("combo") })
		{
			FCELLOSimInput Input = Base;
			FCELLOSimCore Sim(Input);
			if (!RunDriven(Sim, MakeProfile(Profile)))
			{
				AddError(FString::Printf(TEXT("%s/%s: 끝나지 않음"), *Tag, Profile));
				continue;
			}
			++Runs;
			for (const FString& V : A4Check(Input, Sim.GetEvents()))
			{
				AddError(FString::Printf(TEXT("%s/%s: %s"), *Tag, Profile, *V));
			}
			const FCELLOSimKpi Actual = CELLOSimKpi::Compute(Input, Sim.GetEvents());
			if (FString(Profile) == TEXT("none") && (Actual.MakespanSec != Expected.MakespanSec || Actual.LateCount != Expected.LateCount))
			{
				AddError(FString::Printf(TEXT("%s: 지연 없음인데 예상과 실행이 다름"), *Tag));
			}
			// 결정이 달라진 정도: 같은 차량·같은 순번에서 고른 셀이 다른 개수
			TMap<FString, int32> Seen;
			int32 Changed = 0, Index = 0;
			TMap<FString, FString> Choice;
			for (const FCELLOSimEvent& E : Sim.GetEvents())
			{
				if (E.Kind == TEXT("vehicle.cellSelected"))
				{
					Choice.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, Index++), E.CellId);
				}
			}
			// 차량별 순번으로 맞추기 위해 차량 안에서 다시 센다
			TMap<FString, FString> A, B;
			TMap<FString, int32> CountA, CountB;
			for (const FCELLOSimEvent& E : Plain.GetEvents()) { if (E.Kind == TEXT("vehicle.cellSelected")) { A.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, CountA.FindOrAdd(E.VehicleId)++), E.CellId); } }
			for (const FCELLOSimEvent& E : Sim.GetEvents()) { if (E.Kind == TEXT("vehicle.cellSelected")) { B.Add(FString::Printf(TEXT("%s#%d"), *E.VehicleId, CountB.FindOrAdd(E.VehicleId)++), E.CellId); } }
			for (const TPair<FString, FString>& P : A) { const FString* O = B.Find(P.Key); Changed += (!O || *O != P.Value) ? 1 : 0; }
			auto Slack = [](const FCELLOSimKpi& K) { return K.bHasDue ? FString::Printf(TEXT("%.0f"), K.MinSlackSec) : FString(TEXT("")); };
			Csv += FString::Printf(TEXT("%s,%s,%s,%s,%.0f,%.0f,%d,%d,%.0f,%.0f,%s,%s,%.0f,%.0f,%.3f,%.3f,%d\n"), *Tag, *Case->GetStringField(TEXT("scenario")), *SpecObj->GetStringField(TEXT("strategyId")), Profile,
				Expected.MakespanSec, Actual.MakespanSec, Expected.LateCount, Actual.LateCount, Expected.TotalTardinessSec, Actual.TotalTardinessSec, *Slack(Expected), *Slack(Actual),
				Expected.SetupTotalSec, Actual.SetupTotalSec, Expected.CellUtilSpreadPct, Actual.CellUtilSpreadPct, Changed);
		}
	}
	FFileHelper::SaveStringToFile(Csv, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Sim/a4_compare_v0.4.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTemp, Display, TEXT("CELLO A4 v0.4 비교: %d회 실행, Saved/Sim/a4_compare_v0.4.csv"), Runs);
	TestTrue(TEXT("실행했음"), Runs > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimA4BufferTest, "CELLO.Sim.A4.Buffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimA4BufferTest::RunTest(const FString& Parameters)
{
	const TArray<TPair<FString, FString>> Specs = {
		{ TEXT("FIFO"), TEXT("{\"strategyId\":\"FIFO\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{}}") },
		{ TEXT("SETUP"), TEXT("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"campaignMax\":40,\"switchBy\":1,\"acceptSame\":0,\"guardSlackSec\":3600}}") },
		{ TEXT("SLACK"), TEXT("{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"priority\":1,\"accept\":0,\"urgentFirst\":0}}") },
	};
	int32 Runs = 0;
	for (const int32 Buffer : { 0, 1, 2 })
	{
		for (const TPair<FString, FString>& Spec : Specs)
		{
			FCELLOSimInput Input;
			FString Error;
			if (!LoadCase(TEXT("v2_due50"), Spec.Value, Buffer, true, Input, Error))
			{
				AddError(Error);
				continue;
			}
			FCELLOSimCore Sim(Input);
			if (!RunDriven(Sim, MakeProfile(TEXT("combo"))))
			{
				AddError(FString::Printf(TEXT("버퍼 %d/%s: 끝나지 않음"), Buffer, *Spec.Key));
				continue;
			}
			++Runs;
			for (const FString& V : A4Check(Input, Sim.GetEvents()))
			{
				AddError(FString::Printf(TEXT("버퍼 %d/%s: %s"), Buffer, *Spec.Key, *V));
			}
			const FCELLOSimKpi K = CELLOSimKpi::Compute(Input, Sim.GetEvents());
			const int32 Blocks = Sim.GetEvents().FilterByPredicate([](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.blockStart"); }).Num();
			UE_LOG(LogTemp, Display, TEXT("CELLO 버퍼 %d %s 복합지연: 완료 %.2fh, 납기 지연 %d대, 셀 막힘 %d회"), Buffer, *Spec.Key, K.MakespanSec / 3600.0, K.LateCount, Blocks);
		}
	}
	TestEqual(TEXT("모두 실행"), Runs, 9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimA4RequiredTest, "CELLO.Sim.A4.Required",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimA4RequiredTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = LoadCases();
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	int32 Runs = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TSharedPtr<FJsonObject> SpecObj = Case->GetObjectField(TEXT("spec"));
		if (!SpecObj->HasField(TEXT("requiredOrderIds")) || SpecObj->GetArrayField(TEXT("requiredOrderIds")).Num() == 0)
		{
			continue;
		}
		const FString Tag = Case->GetStringField(TEXT("tag"));
		FCELLOSimInput Input;
		FString Error;
		if (!LoadCase(Case->GetStringField(TEXT("scenario")), SpecToString(SpecObj), 3, true, Input, Error))
		{
			AddError(Error);
			continue;
		}
		for (const TCHAR* Profile : { TEXT("none"), TEXT("combo") })
		{
			FCELLOSimInput Run = Input;
			FCELLOSimCore Sim(Run);
			if (!RunDriven(Sim, MakeProfile(Profile)))
			{
				AddError(FString::Printf(TEXT("%s/%s: 끝나지 않음"), *Tag, Profile));
				continue;
			}
			++Runs;
			int32 Late = 0;
			double Tard = 0.0;
			RequiredTardiness(Run, Sim.GetEvents(), Late, Tard);
			const FCELLOSimKpi K = CELLOSimKpi::Compute(Run, Sim.GetEvents());
			UE_LOG(LogTemp, Display, TEXT("CELLO 필수주문 %s %s: 필수 지연 %d건 %.0f초, 전체 지연 %d대, 완료 %.2fh"), *Tag, Profile, Late, Tard, K.LateCount, K.MakespanSec / 3600.0);
		}
	}
	TestTrue(TEXT("필수 주문 사례를 실행했음"), Runs > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimA4ActualsTest, "CELLO.Sim.A4.Actuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 복합 지연 실행의 실적을 docs/06 §5 묶음(seq, events 200개씩)으로 Saved/Sim/actuals/<tag>__combo/ 에 쓴다.
// Java LedgerReplay가 이 묶음을 읽어(순서 섞기·중복·누락 포함) 실행 KPI를 만들고, 여기서 계산한 KPI(executed_kpi.json)와 같은지 본다.
bool FCELLOSimA4ActualsTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = LoadCases();
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	int32 Written = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Tag = Case->GetStringField(TEXT("tag"));
		if (!Tag.StartsWith(TEXT("v2_due50__")) || Tag.Contains(TEXT("tuned")) || Tag.Contains(TEXT("required")))
		{
			continue;
		}
		FCELLOSimInput Input;
		FString Error;
		if (!LoadCase(Case->GetStringField(TEXT("scenario")), SpecToString(Case->GetObjectField(TEXT("spec"))), 3, true, Input, Error))
		{
			AddError(Error);
			continue;
		}
		FCELLOSimCore Sim(Input);
		if (!RunDriven(Sim, MakeProfile(TEXT("combo"))))
		{
			AddError(FString::Printf(TEXT("%s: 끝나지 않음"), *Tag));
			continue;
		}
		const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Sim/actuals"), Tag + TEXT("__combo"));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		const TArray<FCELLOSimEvent>& Events = Sim.GetEvents();
		int32 Seq = 0;
		for (int32 Start = 0; Start < Events.Num(); Start += 200)
		{
			TSharedRef<FJsonObject> Batch = MakeShared<FJsonObject>();
			Batch->SetNumberField(TEXT("seq"), ++Seq);
			Batch->SetArrayField(TEXT("events"), CELLOSimExport::EventValues(TConstArrayView<FCELLOSimEvent>(Events.GetData() + Start, FMath::Min(200, Events.Num() - Start))));
			FString Text;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
			FJsonSerializer::Serialize(Batch, Writer);
			FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir, FString::Printf(TEXT("batch_%04d.json"), Seq)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		FFileHelper::SaveStringToFile(CELLOSimKpi::Compute(Input, Events).ToJson(), *FPaths::Combine(Dir, TEXT("executed_kpi.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("%d"), Seq), *FPaths::Combine(Dir, TEXT("last_seq.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		++Written;
	}
	UE_LOG(LogTemp, Display, TEXT("CELLO A4 실적 파일: %d개 실행 기록"), Written);
	TestTrue(TEXT("실적을 썼음"), Written > 0);
	return true;
}

#endif
