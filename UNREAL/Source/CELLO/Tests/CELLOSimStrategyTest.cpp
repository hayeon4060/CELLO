// 목적별 스케줄링 전략의 Unreal 구현 시험. 규칙은 docs/09, 계약은 docs/11.
//  CELLO.Sim.StrategySpec     전략 지시서 검증(전략 ID, 규칙 버전, 파라미터 이름)
//  CELLO.Sim.Strategy         시험 사례(MES/backend/plan/testvectors/strategy_cases.json)마다
//                             (1) 전 차량 완료와 물리 제약, (2) Java 계산기 결과(Saved/Sim/plan_<tag>.json)와 사건 일치 확인
// Java 결과 만들기: cd MES/backend/plan && java -cp out cello.plan.ExportPlans testvectors/strategy_cases.json ../../../UNREAL/TestData ../../../UNREAL/Saved/Sim  (v0.4·v0.5 사례 파일도 같은 방법으로)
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
#include "../Sim/CELLOSimStrategy.h"
#include "CELLOSimCaseFiles.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimStrategySpecTest, "CELLO.Sim.StrategySpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimStrategySpecTest::RunTest(const FString& Parameters)
{
	FCELLOSimStrategySpec Spec;
	FString Error;
	TestTrue(TEXT("정상 지시서"), CELLOSimLoader::ParseStrategy(
		TEXT("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"campaignMax\":4,\"cellTolSec\":1200},\"requiredOrderIds\":[\"O-0007\"]}"), Spec, Error));
	TestEqual(TEXT("전략 ID"), Spec.StrategyId, FString(TEXT("SETUP")));
	TestEqual(TEXT("파라미터"), Spec.Param(TEXT("campaignMax"), 0), 4.0);
	TestEqual(TEXT("기본값"), Spec.Param(TEXT("switchBy"), 0), 0.0);
	TestTrue(TEXT("필수 주문"), Spec.RequiredOrderIds.Contains(TEXT("O-0007")));

	TestFalse(TEXT("알 수 없는 전략"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"RANDOM\",\"ruleSetVersion\":\"0.3.0-draft\"}"), Spec, Error));
	TestFalse(TEXT("규칙 버전 불일치는 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"FIFO\",\"ruleSetVersion\":\"0.2.0-draft\"}"), Spec, Error));
	TestTrue(TEXT("버전 불일치 메시지"), Error.Contains(TEXT("규칙 버전")));
	TestFalse(TEXT("모르는 파라미터는 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"campaignMax\":4}}"), Spec, Error));
	TestTrue(TEXT("공통 파라미터는 모든 전략이 받음"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"FIFO\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"maxWip\":24}}"), Spec, Error));
	TestFalse(TEXT("숫자가 아닌 파라미터는 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"priority\":\"x\"}}"), Spec, Error));
	// v0.4: 0.4 지시서는 0.4 이름을 받고, 0.3 지시서는 0.4 이름을 거부한다. 0.2는 계속 거부.
	TestTrue(TEXT("0.4 지시서 수락"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"BALANCE\",\"ruleSetVersion\":\"0.4.0-draft\",\"params\":{\"balanceBy\":2,\"loadTolSec\":3600,\"cellSetupFirst\":1,\"dueGuard\":1,\"guardMarginSec\":14400}}"), Spec, Error));
	TestTrue(TEXT("0.4 MAKESPAN 이름"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"MAKESPAN\",\"ruleSetVersion\":\"0.4.0-draft\",\"params\":{\"bnStreams\":1,\"bnCellTolSec\":600,\"dueGuard\":0}}"), Spec, Error));
	TestTrue(TEXT("0.4 SETUP 이름"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.4.0-draft\",\"params\":{\"guardSameModel\":0,\"guardMarginSec\":3600}}"), Spec, Error));
	TestFalse(TEXT("0.3 지시서는 0.4 이름 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"BALANCE\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"balanceBy\":2}}"), Spec, Error));
	TestFalse(TEXT("0.4에서도 다른 전략의 이름은 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.4.0-draft\",\"params\":{\"dueGuard\":1}}"), Spec, Error));
	TestTrue(TEXT("0.5 지시서 수락"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"MAKESPAN\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{\"bnPlan\":1,\"planMarginSec\":3600,\"dueGuard\":0}}"), Spec, Error));
	TestFalse(TEXT("0.4 지시서는 0.5 이름 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"MAKESPAN\",\"ruleSetVersion\":\"0.4.0-draft\",\"params\":{\"bnPlan\":1}}"), Spec, Error));
	TestFalse(TEXT("0.5에서도 다른 전략의 이름은 거부"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"SETUP\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{\"bnPlan\":1}}"), Spec, Error));
	TestFalse(TEXT("0.4.1은 거부(정확히 같은 문자열만)"), CELLOSimLoader::ParseStrategy(TEXT("{\"strategyId\":\"FIFO\",\"ruleSetVersion\":\"0.4.1-draft\"}"), Spec, Error));
	TestFalse(TEXT("JSON이 아니면 거부"), CELLOSimLoader::ParseStrategy(TEXT("not json"), Spec, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimStrategyTest, "CELLO.Sim.Strategy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
	FString StrategyScenarioDirectory(const FString& Name)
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

	/** 사건에서 물리 제약을 확인한다. 위반 설명 목록(비면 통과). */
	TArray<FString> CheckConstraints(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events)
	{
		TArray<FString> Out;
		TMap<FString, FString> CellType;
		for (const FCELLOSimCellDef& Cell : Input.Cells)
		{
			CellType.Add(Cell.CellId, Cell.Type);
		}
		TMap<FString, FString> Occupant;
		TMap<FString, int32> Stage;
		TMap<FString, FString> ModelOf;
		for (const FCELLOSimVehicleOrder& Vehicle : Input.Vehicles)
		{
			ModelOf.Add(Vehicle.VehicleId, Vehicle.Model);
		}
		int32 Completed = 0;
		for (const FCELLOSimEvent& Event : Events)
		{
			if (Event.Kind == TEXT("vehicle.cellIn"))
			{
				if (const FString* Other = Occupant.Find(Event.CellId))
				{
					Out.Add(FString::Printf(TEXT("%s 셀 이중 점유: %s 작업 중인데 %s 진입(t=%.0f)"), *Event.CellId, **Other, *Event.VehicleId, Event.Time));
				}
				Occupant.Add(Event.CellId, Event.VehicleId);
				const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(ModelOf.FindChecked(Event.VehicleId));
				int32& Index = Stage.FindOrAdd(Event.VehicleId);
				if (!Flow.IsValidIndex(Index) || Flow[Index] != CellType.FindRef(Event.CellId))
				{
					Out.Add(FString::Printf(TEXT("%s 공정 순서 위반(%s)"), *Event.VehicleId, *Event.CellId));
				}
				++Index;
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
			Out.Add(FString::Printf(TEXT("전 차량 미완료: %d/%d"), Completed, Input.Vehicles.Num()));
		}
		return Out;
	}
}

bool FCELLOSimStrategyTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FJsonObject> Doc = CELLOSimCaseFiles::LoadAll();
	if (!Doc.IsValid())
	{
		AddError(TEXT("시험 사례 파일을 읽을 수 없음"));
		return false;
	}
	const TSharedPtr<FJsonObject> Cond = Doc->GetObjectField(TEXT("conditions"));
	const FString MapDir = FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Cond->GetStringField(TEXT("map")));

	int32 Compared = 0, Ran = 0;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Tag = Case->GetStringField(TEXT("tag"));
		const FString Scenario = Case->GetStringField(TEXT("scenario"));
		const FString Directory = StrategyScenarioDirectory(Scenario);
		if (Directory.IsEmpty())
		{
			AddError(FString::Printf(TEXT("%s: 시나리오 %s를 찾을 수 없음"), *Tag, *Scenario));
			continue;
		}

		FString SpecJson;
		{
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&SpecJson);
			FJsonSerializer::Serialize(Case->GetObjectField(TEXT("spec")).ToSharedRef(), Writer);
		}
		FCELLOSimInput Input;
		FString Error;
		if (!CELLOSimLoader::LoadFromDirectory(Directory, Input, Error)
			|| !CELLOSimLoader::ApplyOverrides(Input, static_cast<int32>(Cond->GetNumberField(TEXT("agv"))), static_cast<int32>(Cond->GetNumberField(TEXT("buffer"))), MapDir, Cond->GetNumberField(TEXT("speedCmPerSec")), Error)
			|| !CELLOSimLoader::SetStrategy(Input, SpecJson, Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Error));
			continue;
		}
		FCELLOSimCore Sim(Input);
		if (!Sim.RunToEnd())
		{
			AddError(FString::Printf(TEXT("%s: 시간 안에 끝나지 않음"), *Tag));
			continue;
		}
		++Ran;
		for (const FString& Violation : CheckConstraints(Input, Sim.GetEvents()))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Violation));
		}

		const FString PlanPath = FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("Sim/plan_%s.json"), *Tag));
		if (!FPaths::FileExists(PlanPath))
		{
			AddWarning(FString::Printf(TEXT("%s: Java 결과 파일이 없어 비교 건너뜀"), *Tag));
			continue;
		}
		TArray<FCELLOSimEvent> Plan;
		if (!CELLOSimExport::Read(PlanPath, Plan, Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Error));
			continue;
		}
		++Compared;
		const TArray<FString> Diffs = CELLOSimExport::Compare(Plan, Sim.GetEvents());
		for (int32 I = 0; I < Diffs.Num() && I < 3; ++I)
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Tag, *Diffs[I]));
		}
		const CELLOSimExport::FSummary Summary = CELLOSimExport::Summarize(Sim.GetEvents());
		UE_LOG(LogTemp, Display, TEXT("CELLO 전략 %s: Java 사건 %d개, Unreal 사건 %d개, 차이 %d건, 완료 %.2fh, 지연 %d대"),
			*Tag, Plan.Num(), Sim.GetEvents().Num(), Diffs.Num(), Summary.EndTime / 3600.0, Summary.Late);
	}
	UE_LOG(LogTemp, Display, TEXT("CELLO 전략 시험: 실행 %d개, Java와 비교 %d개"), Ran, Compared);
	TestTrue(TEXT("실행한 사례가 있음"), Ran > 0);
	TestTrue(TEXT("Java 결과와 비교한 사례가 있음"), Compared > 0);
	return true;
}

#endif
