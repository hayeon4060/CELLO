// 셀 고장·복구 시험(docs/21).
//  CELLO.Sim.Disruption.Loader       시나리오 파일의 잘못된 값 거부
//  CELLO.Sim.Disruption.WorkResume   작업·셋업 중 고장: 남은 시간을 보존했다가 이어서 한다
//  CELLO.Sim.Disruption.Rules        5전략 × 셀 5개 × 대응 2가지: 전 차량 완료, 고장 셀 작업·배정 없음, 공정 순서·이중 점유 없음, 복구 뒤 다시 사용
//  CELLO.Sim.Disruption.AllDown      대신할 셀이 없으면 기다렸다가 복구 뒤 끝난다. 복구 신호가 없으면 못 끝난 이유를 남긴다
//  CELLO.Sim.Disruption.Confirm      화면이 완료를 알려 주는 방식(bExternalCompletion)에서도 결과가 같고, 늦어져도 끝난다
//  CELLO.Sim.WorkDelay.Input         작업 지연 입력: 숫자가 아니거나 유한하지 않은 시각·시간은 거부한다
//  CELLO.Sim.WorkDelay.Cell          셀 작업 늘리기(DelayCellWork): 작업 중이면 지금 차, 아니면 다음 작업이 그만큼 늦게 끝난다
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimExport.h"
#include "../Sim/CELLOSimKpi.h"
#include "../Sim/CELLOSimLoader.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimDisruptionLoaderTest, "CELLO.Sim.Disruption.Loader", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimDisruptionWorkResumeTest, "CELLO.Sim.Disruption.WorkResume", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimDisruptionRulesTest, "CELLO.Sim.Disruption.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimDisruptionAllDownTest, "CELLO.Sim.Disruption.AllDown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimDisruptionConfirmTest, "CELLO.Sim.Disruption.Confirm", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimWorkDelayCellTest, "CELLO.Sim.WorkDelay.Cell", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimWorkDelayInputTest, "CELLO.Sim.WorkDelay.Input", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimSingleActualDelayTest, "CELLO.Sim.ActualDelay.SingleConfirmation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace CELLOSimDisruption
{
	const TCHAR* const Strategies[] = { TEXT("FIFO"), TEXT("MAKESPAN"), TEXT("SLACK"), TEXT("SETUP"), TEXT("BALANCE") };

	bool Load(const TCHAR* StrategyId, FCELLOSimInput& Input, FString& Error)
	{
		const FString Json = FString::Printf(TEXT("{\"strategyId\":\"%s\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{}}"), StrategyId);
		return CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/common_60")), Input, Error)
			&& CELLOSimLoader::SetStrategy(Input, Json, Error);
	}

	FCELLOSimCellStatusChange Down(const TCHAR* CellId, double Time, double Duration)
	{
		FCELLOSimCellStatusChange Change;
		Change.ScenarioId = TEXT("TEST");
		Change.CellId = CellId;
		Change.Time = Time;
		Change.DurationSec = Duration;
		Change.Source = TEXT("SIMULATION");
		return Change;
	}

	/** 기다리는 일을 끝났다고 확인해 주며 돌린다. LateSec만큼 늦게 끝난 것으로 알린다. */
	bool RunConfirmed(FCELLOSimCore& Sim, double LateSec)
	{
		for (int32 Guard = 0; Guard < 1000000 && !Sim.IsSettled(); ++Guard)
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
						Sim.ConfirmArrival(Item.VehicleId, Item.DueTime + LateSec);
					}
					else if (Item.Kind == TEXT("work"))
					{
						Sim.ConfirmWorkDone(Item.VehicleId, Item.DueTime + LateSec);
					}
					else
					{
						Sim.ConfirmReturn(Item.AgvId, Item.DueTime + LateSec);
					}
				}
			}
			Sim.Step();
		}
		return Sim.IsSettled();
	}

	/** 사건을 처음부터 훑어 지켜야 할 조건을 검사한다. 어긋난 첫 내용을 돌려준다. */
	FString Check(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events)
	{
		TMap<FString, FString> TypeOf, InCell, ModelOf;
		TMap<FString, int32> StepOf, UpCount;
		TMap<FString, double> InAt, WorkSec, DownAt, DownTotal, DownAtIn;
		for (const FCELLOSimCellDef& Cell : Input.Cells)
		{
			TypeOf.Add(Cell.CellId, Cell.Type);
			++UpCount.FindOrAdd(Cell.Type);
		}
		for (const FCELLOSimVehicleOrder& Order : Input.Vehicles)
		{
			ModelOf.Add(Order.VehicleId, Order.Model);
		}
		for (const FCELLOSimEvent& E : Events)
		{
			const FString Where = FString::Printf(TEXT("%.0f초 %s %s %s"), E.Time, *E.Kind, *E.VehicleId, *E.CellId);
			const bool bDown = DownAt.Contains(E.CellId);
			if (E.Kind == TEXT("cell.down"))
			{
				DownAt.Add(E.CellId, E.Time);
				--UpCount.FindOrAdd(TypeOf.FindRef(E.CellId));
			}
			else if (E.Kind == TEXT("cell.up"))
			{
				DownTotal.FindOrAdd(E.CellId) += E.Time - DownAt.FindRef(E.CellId);
				DownAt.Remove(E.CellId);
				++UpCount.FindOrAdd(TypeOf.FindRef(E.CellId));
			}
			else if (E.Kind == TEXT("vehicle.cellSelected"))
			{
				if (Input.bAvoidDownCells && bDown && UpCount.FindRef(TypeOf.FindRef(E.CellId)) > 0)
				{
					return Where + TEXT(": 고장 난 셀을 골랐다");
				}
			}
			else if (E.Kind == TEXT("agv.depart"))
			{
				if (Input.bAvoidDownCells && bDown)
				{
					return Where + TEXT(": 고장 난 셀로 출발했다");
				}
			}
			else if (E.Kind == TEXT("vehicle.setup") || E.Kind == TEXT("vehicle.cellIn"))
			{
				if (bDown)
				{
					return Where + TEXT(": 고장 난 셀에서 작업을 시작했다");
				}
				const FString Holder = InCell.FindRef(E.CellId);
				if (!Holder.IsEmpty() && Holder != E.VehicleId)
				{
					return Where + TEXT(": 셀에 차가 두 대다");
				}
				InCell.Add(E.CellId, E.VehicleId);
				if (E.Kind == TEXT("vehicle.cellIn"))
				{
					const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(ModelOf.FindRef(E.VehicleId));
					const int32 Step = StepOf.FindRef(E.VehicleId);
					if (Step >= Flow.Num() || Flow[Step] != TypeOf.FindRef(E.CellId))
					{
						return Where + TEXT(": 공정 순서가 다르다");
					}
					InAt.Add(E.VehicleId, E.Time);
					WorkSec.Add(E.VehicleId, E.DurationSec);
					DownAtIn.Add(E.VehicleId, DownTotal.FindRef(E.CellId));
				}
			}
			else if (E.Kind == TEXT("vehicle.cellOut"))
			{
				InCell.Add(E.CellId, FString());
				++StepOf.FindOrAdd(E.VehicleId);
				const double Stopped = DownTotal.FindRef(E.CellId) - DownAtIn.FindRef(E.VehicleId);
				const double Worked = E.Time - InAt.FindRef(E.VehicleId) - Stopped;
				// 사건은 스텝(1초) 단위로 난다. 늦은 완료 확인이 있으면 더 길 수 있다.
				if (Worked < WorkSec.FindRef(E.VehicleId) - 1e-6 || (!Input.bExternalCompletion && Worked > WorkSec.FindRef(E.VehicleId) + Input.StepSec))
				{
					return Where + FString::Printf(TEXT(": 작업 %.0f초를 %.0f초 했다"), WorkSec.FindRef(E.VehicleId), Worked);
				}
			}
			else if (E.Kind == TEXT("vehicle.completed") && StepOf.FindRef(E.VehicleId) != Input.ProcessFlow.FindChecked(ModelOf.FindRef(E.VehicleId)).Num())
			{
				return Where + TEXT(": 공정을 다 거치지 않았다");
			}
		}
		return FString();
	}

	const FCELLOSimEvent* Find(const TArray<FCELLOSimEvent>& Events, const TCHAR* Kind, const FString& CellId, double After)
	{
		return Events.FindByPredicate([&](const FCELLOSimEvent& E) { return E.Kind == Kind && E.CellId == CellId && E.Time >= After; });
	}
}

bool FCELLOSimDisruptionLoaderTest::RunTest(const FString& Parameters)
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimDisruption::Load(TEXT("FIFO"), Input, Error))
	{
		AddError(Error);
		return false;
	}
	auto Json = [](const TCHAR* Events) { return FString::Printf(TEXT("{\"scenarioId\":\"T\",\"events\":[%s]}"), Events); };
#define CELLO_CELL_EVENT "{\"eventType\":\"CELL_STATUS_CHANGED\",\"resourceType\":\"CELL\",\"resourceId\":"
	TestTrue(TEXT("고장과 지속시간"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"UNAVAILABLE\",\"simulationTime\":100,\"duration\":60}")), Error));
	TestTrue(TEXT("기본은 규칙 기반 대응"), Input.bAvoidDownCells && Input.CellStatusChanges.Num() == 1);
	TestTrue(TEXT("고장과 복구 사건"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"UNAVAILABLE\",\"simulationTime\":100}," CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"AVAILABLE\",\"simulationTime\":200}")), Error));
	TestTrue(TEXT("대응 제한"), CELLOSimLoader::SetDisruptionResponse(Input, TEXT("LIMITED"), Error) && !Input.bAvoidDownCells);
	TestFalse(TEXT("모르는 대응"), CELLOSimLoader::SetDisruptionResponse(Input, TEXT("AUTO"), Error));
	TestFalse(TEXT("모르는 셀"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-09\",\"status\":\"UNAVAILABLE\",\"simulationTime\":100}")), Error));
	TestFalse(TEXT("모르는 상태"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"BROKEN\",\"simulationTime\":100}")), Error));
	TestFalse(TEXT("시각 없음"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"UNAVAILABLE\"}")), Error));
	TestFalse(TEXT("겹친 고장"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"UNAVAILABLE\",\"simulationTime\":100,\"duration\":60}," CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"UNAVAILABLE\",\"simulationTime\":120,\"duration\":60}")), Error));
	TestFalse(TEXT("고장 없이 복구"), CELLOSimLoader::SetDisruption(Input, Json(TEXT(CELLO_CELL_EVENT "\"TRIM-02\",\"status\":\"AVAILABLE\",\"simulationTime\":100}")), Error));
	TestFalse(TEXT("아직 지원하지 않는 자원"), CELLOSimLoader::SetDisruption(Input, Json(TEXT("{\"eventType\":\"CELL_STATUS_CHANGED\",\"resourceType\":\"AGV\",\"resourceId\":\"AGV-01\",\"status\":\"UNAVAILABLE\",\"simulationTime\":1}")), Error));
#undef CELLO_CELL_EVENT
	return true;
}

bool FCELLOSimDisruptionWorkResumeTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	FCELLOSimInput Input;
	FString Error;
	if (!Load(TEXT("FIFO"), Input, Error))
	{
		AddError(Error);
		return false;
	}
	FCELLOSimCore Normal(Input);
	Normal.RunToEnd();
	// 정상 실행에서 TRIM-02의 첫 작업과 MRG의 첫 셋업을 찾아 그 가운데에서 고장을 낸다.
	const FCELLOSimEvent* Work = Find(Normal.GetEvents(), TEXT("vehicle.cellIn"), TEXT("TRIM-02"), 0.0);
	const FCELLOSimEvent* Setup = Normal.GetEvents().FindByPredicate([](const FCELLOSimEvent& E) { return E.Kind == TEXT("vehicle.setup"); });
	if (!TestNotNull(TEXT("작업"), Work) || !TestNotNull(TEXT("셋업"), Setup))
	{
		return false;
	}
	{
		FCELLOSimInput Broken = Input;
		Broken.CellStatusChanges.Add(Down(TEXT("TRIM-02"), Work->Time + 100.0, 1000.0));
		FCELLOSimCore Sim(Broken);
		TestTrue(TEXT("작업 중 고장 뒤 완료"), Sim.RunToEnd());
		const FCELLOSimEvent* Paused = Find(Sim.GetEvents(), TEXT("vehicle.workPaused"), TEXT("TRIM-02"), 0.0);
		const FCELLOSimEvent* Resumed = Find(Sim.GetEvents(), TEXT("vehicle.workResumed"), TEXT("TRIM-02"), 0.0);
		const FCELLOSimEvent* Out = Find(Sim.GetEvents(), TEXT("vehicle.cellOut"), TEXT("TRIM-02"), 0.0);
		TestTrue(TEXT("멈춤·재개 기록"), Paused && Resumed && Paused->VehicleId == Work->VehicleId && Resumed->VehicleId == Work->VehicleId);
		TestTrue(TEXT("남은 시간 보존"), Paused && Resumed && Paused->DurationSec == Work->DurationSec - 100.0 && Resumed->DurationSec == Paused->DurationSec);
		TestTrue(TEXT("고장 시간만큼만 늦게 끝남"), Out && Out->Time == Work->Time + Work->DurationSec + 1000.0);
		// 멈춰 있던 시간은 가동 시간이 아니다.
		double NormalBusy = 0.0, Busy = 0.0;
		const FCELLOSimKpi A = CELLOSimKpi::Compute(Input, Normal.GetEvents());
		const FCELLOSimKpi B = CELLOSimKpi::Compute(Broken, Sim.GetEvents());
		for (int32 I = 0; I < A.CellUtil.Num(); ++I)
		{
			NormalBusy += A.CellUtil[I].Value * A.MakespanSec;
			Busy += B.CellUtil[I].Value * B.MakespanSec;
		}
		TestEqual(TEXT("작업 시간 합(셋업 제외)이 같음"), Busy - B.SetupTotalSec, NormalBusy - A.SetupTotalSec, 1e-3);
	}
	{
		FCELLOSimInput Broken = Input;
		Broken.CellStatusChanges.Add(Down(*Setup->CellId, Setup->Time + 60.0, 600.0));
		FCELLOSimCore Sim(Broken);
		TestTrue(TEXT("셋업 중 고장 뒤 완료"), Sim.RunToEnd());
		const FCELLOSimEvent* In = Find(Sim.GetEvents(), TEXT("vehicle.cellIn"), Setup->CellId, Setup->Time);
		TestTrue(TEXT("남은 셋업을 마치고 작업 시작"), In && In->VehicleId == Setup->VehicleId && In->Time == Setup->Time + Setup->DurationSec + 600.0);
	}
	{
		// 실행이 끝난 뒤의 고장은 아무것도 바꾸지 않는다.
		FCELLOSimInput Later = Input;
		Later.CellStatusChanges.Add(Down(TEXT("TRIM-02"), Normal.GetTime() + 1000.0, 600.0));
		FCELLOSimCore Sim(Later);
		Sim.RunToEnd();
		TestTrue(TEXT("고장이 나지 않으면 정상과 같음"), CELLOSimExport::Compare(Normal.GetEvents(), Sim.GetEvents()).IsEmpty());
	}
	return true;
}

bool FCELLOSimDisruptionRulesTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	int32 Runs = 0, Redirected = 0, Reassigned = 0;
	for (const TCHAR* StrategyId : Strategies)
	{
		FCELLOSimInput Input;
		FString Error;
		if (!Load(StrategyId, Input, Error))
		{
			AddError(Error);
			return false;
		}
		for (const TCHAR* CellId : { TEXT("TRIM-02"), TEXT("MRG-01"), TEXT("FLEX-02"), TEXT("FINAL-01"), TEXT("INSP-02") })
		{
			for (const bool bAvoid : { true, false })
			{
				FCELLOSimInput Broken = Input;
				Broken.bAvoidDownCells = bAvoid;
				Broken.CellStatusChanges.Add(Down(CellId, 14400.0, 3600.0));
				FCELLOSimCore Sim(Broken);
				const FString Name = FString::Printf(TEXT("%s %s %s"), StrategyId, CellId, bAvoid ? TEXT("RULE") : TEXT("LIMITED"));
				TestTrue(Name + TEXT(": 전 차량 완료"), Sim.RunToEnd());
				const FString Bad = Check(Broken, Sim.GetEvents());
				TestTrue(Name + TEXT(": ") + Bad, Bad.IsEmpty());
				const FCELLOSimEvent* DownEvent = Find(Sim.GetEvents(), TEXT("cell.down"), CellId, 0.0);
				const FCELLOSimEvent* UpEvent = Find(Sim.GetEvents(), TEXT("cell.up"), CellId, 0.0);
				TestTrue(Name + TEXT(": 정한 시각에 고장·복구"), DownEvent && UpEvent && DownEvent->Time == 14400.0 && UpEvent->Time == 18000.0 && UpEvent->DurationSec == 3600.0);
				TestNotNull(Name + TEXT(": 복구 뒤 다시 작업"), Find(Sim.GetEvents(), TEXT("vehicle.cellIn"), CellId, 18000.0));
				for (const FCELLOSimEvent& E : Sim.GetEvents())
				{
					const bool bRedirect = E.Kind == TEXT("vehicle.redirected");
					const bool bReassign = E.Kind == TEXT("vehicle.reassigned");
					Redirected += bRedirect ? 1 : 0;
					Reassigned += bReassign ? 1 : 0;
					if ((bRedirect || bReassign) && (!bAvoid || E.From != CellId))
					{
						AddError(Name + TEXT(": 배정 변경 기록이 잘못됐다"));
					}
				}
				++Runs;
			}
		}
	}
	TestTrue(TEXT("고장 때문에 다른 셀로 간 차가 있다"), Redirected > 0);
	AddInfo(FString::Printf(TEXT("%d회 실행, 다른 셀로 배정 %d건, 정해 둔 셀 변경 %d건"), Runs, Redirected, Reassigned));
	return true;
}

bool FCELLOSimDisruptionAllDownTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	int32 Reassigned = 0;
	for (const TCHAR* StrategyId : { TEXT("FIFO"), TEXT("MAKESPAN") })
	{
		FCELLOSimInput Input;
		FString Error;
		if (!Load(StrategyId, Input, Error))
		{
			AddError(Error);
			return false;
		}
		// 두 검사 셀이 함께 고장. 하나가 먼저 복구되면, 아직 고장인 셀을 정해 두고 못 떠난 차는 셀을 다시 고른다.
		for (const bool bFirst : { true, false })
		{
			FCELLOSimInput Both = Input;
			Both.CellStatusChanges = { Down(TEXT("INSP-01"), 14400.0, bFirst ? 3600.0 : 7200.0), Down(TEXT("INSP-02"), 14400.0, bFirst ? 7200.0 : 3600.0) };
			const FString Late = bFirst ? TEXT("INSP-02") : TEXT("INSP-01");
			FCELLOSimCore Sim(Both);
			TestTrue(TEXT("모두 고장이었다가 복구되면 완료"), Sim.RunToEnd());
			const FString Bad = Check(Both, Sim.GetEvents());
			TestTrue(TEXT("모두 고장: ") + Bad, Bad.IsEmpty());
			for (const FCELLOSimEvent& E : Sim.GetEvents())
			{
				if (E.Kind == TEXT("vehicle.reassigned"))
				{
					++Reassigned;
					TestTrue(TEXT("먼저 복구된 셀로 다시 배정"), E.From == Late && E.To != Late && E.Time == 18000.0);
				}
			}
		}

		// 복구 신호가 없는 고장. 끝나지 못한 이유가 남고, 신호가 오면 이어서 끝난다.
		FCELLOSimInput Manual = Input;
		Manual.CellStatusChanges = { Down(TEXT("INSP-01"), 14400.0, 0.0), Down(TEXT("INSP-02"), 14400.0, 0.0) };
		FCELLOSimCore Waiting(Manual);
		TestFalse(TEXT("복구 신호가 없으면 못 끝난다"), Waiting.RunToEnd(100000.0));
		TestTrue(TEXT("못 끝난 이유"), Waiting.DescribeUnfinished().Contains(TEXT("INSP-01")));
		FCELLOSimCellStatusChange Up;
		Up.CellId = TEXT("INSP-01");
		Up.bAvailable = true;
		Up.Source = TEXT("MANUAL");
		TestTrue(TEXT("수동 복구"), Waiting.ApplyCellStatus(Up));
		TestFalse(TEXT("이미 복구된 셀"), Waiting.ApplyCellStatus(Up));
		// INSP-02로 이미 떠난 차는 그 셀이 복구될 때까지 기다린다(출발한 차는 돌리지 않는 정책). 남은 이유에 그 셀만 나온다.
		TestFalse(TEXT("한 셀만 복구"), Waiting.RunToEnd(100000.0));
		TestTrue(TEXT("남은 셀이 이유로 남는다"), Waiting.DescribeUnfinished().Contains(TEXT("INSP-02")) && !Waiting.DescribeUnfinished().Contains(TEXT("INSP-01")));
		Up.CellId = TEXT("INSP-02");
		TestTrue(TEXT("나머지 셀 복구"), Waiting.ApplyCellStatus(Up));
		TestTrue(TEXT("모두 복구한 뒤 완료"), Waiting.RunToEnd());
		TestTrue(TEXT("다 끝나면 이유가 없다"), Waiting.DescribeUnfinished().IsEmpty());
		const FString Bad2 = Check(Manual, Waiting.GetEvents());
		TestTrue(TEXT("수동 복구: ") + Bad2, Bad2.IsEmpty());
	}
	TestTrue(TEXT("다시 배정한 차가 있다"), Reassigned > 0);
	return true;
}

bool FCELLOSimDisruptionConfirmTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	for (const TCHAR* StrategyId : Strategies)
	{
		for (const TCHAR* CellId : { TEXT("TRIM-02"), TEXT("MRG-01") })
		{
			FCELLOSimInput Input;
			FString Error;
			if (!Load(StrategyId, Input, Error))
			{
				AddError(Error);
				return false;
			}
			Input.CellStatusChanges.Add(Down(CellId, 14400.0, 3600.0));
			FCELLOSimCore Plain(Input);
			Plain.RunToEnd();
			Input.bExternalCompletion = true;
			FCELLOSimCore Confirmed(Input);
			const FString Name = FString::Printf(TEXT("%s %s"), StrategyId, CellId);
			TestTrue(Name + TEXT(": 완료 확인 방식 완료"), RunConfirmed(Confirmed, 0.0));
			TestTrue(Name + TEXT(": 늦지 않으면 같은 결과"), CELLOSimExport::Compare(Plain.GetEvents(), Confirmed.GetEvents()).IsEmpty());
			FCELLOSimCore Late(Input);
			TestTrue(Name + TEXT(": 20초씩 늦어도 완료"), RunConfirmed(Late, 20.0));
			const FString Bad = Check(Input, Late.GetEvents());
			TestTrue(Name + TEXT(" 늦음: ") + Bad, Bad.IsEmpty());
		}
	}
	return true;
}

bool FCELLOSimSingleActualDelayTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	FCELLOSimInput Input;
	FString Error;
	if (!Load(TEXT("FIFO"), Input, Error))
	{
		AddError(Error);
		return false;
	}
	// Isolate one vehicle so the expected KPI and downstream shift are exact.
	Input.Vehicles.SetNum(1);
	FCELLOSimCore Baseline(Input);
	if (!TestTrue(TEXT("Baseline completes"), Baseline.RunToEnd()))
	{
		return false;
	}
	Input.bExternalCompletion = true;
	FCELLOSimCore Zero(Input);
	TestTrue(TEXT("Zero-delay confirmations settle"), RunConfirmed(Zero, 0.0));
	TestTrue(TEXT("Zero delay preserves all events"), CELLOSimExport::Compare(Baseline.GetEvents(), Zero.GetEvents()).IsEmpty());

	for (const bool bMove : { true, false })
	{
		FCELLOSimCore Sim(Input);
		const TCHAR* Target = bMove ? TEXT("move") : TEXT("work");
		const TCHAR* Completion = bMove ? TEXT("agv.arrive") : TEXT("vehicle.cellOut");
		const double Delay = bMove ? 120.0 : 600.0;
		bool bInjected = false;
		for (int32 Guard = 0; Guard < 1000000 && !Sim.IsSettled(); ++Guard)
		{
			if (Sim.IsHolding())
			{
				for (const FCELLOSimCore::FInFlight& Item : Sim.GetInFlight())
				{
					if (!Item.bAwaiting)
					{
						continue;
					}
					const bool bInject = !bInjected && Item.Kind == Target;
					const double At = Item.DueTime + (bInject ? Delay : 0.0);
					if (Item.Kind == TEXT("move"))
					{
						TestTrue(TEXT("Arrival confirmation accepted"), Sim.ConfirmArrival(Item.VehicleId, At));
						if (bInject)
						{
							TestFalse(TEXT("Duplicate arrival rejected"), Sim.ConfirmArrival(Item.VehicleId, At + Delay));
						}
					}
					else if (Item.Kind == TEXT("work"))
					{
						TestTrue(TEXT("Work confirmation accepted"), Sim.ConfirmWorkDone(Item.VehicleId, At));
						if (bInject)
						{
							TestFalse(TEXT("Duplicate work completion rejected"), Sim.ConfirmWorkDone(Item.VehicleId, At + Delay));
						}
					}
					else
					{
						TestTrue(TEXT("Return confirmation accepted"), Sim.ConfirmReturn(Item.AgvId, At));
					}
					bInjected |= bInject;
				}
			}
			Sim.Step();
		}
		TestTrue(TEXT("Single delay injected and run settled"), bInjected && Sim.IsSettled());
		const TArray<FCELLOSimEvent>& Events = Sim.GetEvents();
		const FString Bad = Check(Input, Events);
		TestTrue(TEXT("Process and cell invariants: ") + Bad, Bad.IsEmpty());
		const auto IsCompletion = [Completion](const FCELLOSimEvent& Event) { return Event.Kind == Completion; };
		const FCELLOSimEvent* Normal = Baseline.GetEvents().FindByPredicate(IsCompletion);
		const FCELLOSimEvent* Delayed = Events.FindByPredicate(IsCompletion);
		TestTrue(TEXT("Target completion shifts once"), Normal && Delayed && Delayed->Time == Normal->Time + Delay);
		TestEqual(TEXT("No extra or missing events"), Events.Num(), Baseline.GetEvents().Num());
		const FCELLOSimKpi KPI = CELLOSimKpi::Compute(Input, Events);
		const FCELLOSimKpi NormalKPI = CELLOSimKpi::Compute(Input, Baseline.GetEvents());
		TestEqual(TEXT("Vehicle completed once"), KPI.Completed, 1);
		TestEqual(TEXT("Makespan includes the actual delay"), KPI.MakespanSec, NormalKPI.MakespanSec + Delay, 1e-6);
		TestEqual(TEXT("Setup count preserved"), KPI.SetupCount, NormalKPI.SetupCount);
	}
	return true;
}

bool FCELLOSimWorkDelayCellTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimDisruption;
	FCELLOSimInput Input;
	FString Error;
	if (!Load(TEXT("FIFO"), Input, Error))
	{
		AddError(Error);
		return false;
	}
	// 차 한 대만 두어 늦어지는 양을 정확히 본다.
	Input.Vehicles.SetNum(1);
	FCELLOSimCore Baseline(Input);
	if (!TestTrue(TEXT("Baseline completes"), Baseline.RunToEnd()))
	{
		return false;
	}
	const auto IsCellIn = [](const FCELLOSimEvent& Event) { return Event.Kind == TEXT("vehicle.cellIn"); };
	const auto IsCellOut = [](const FCELLOSimEvent& Event) { return Event.Kind == TEXT("vehicle.cellOut"); };
	const FCELLOSimEvent* FirstIn = Baseline.GetEvents().FindByPredicate(IsCellIn);
	const FCELLOSimEvent* FirstOut = Baseline.GetEvents().FindByPredicate(IsCellOut);
	if (!TestTrue(TEXT("Baseline has a cell work"), FirstIn && FirstOut))
	{
		return false;
	}
	const FString CellId = FirstIn->CellId;
	const double Extra = 600.0;
	const FCELLOSimKpi NormalKpi = CELLOSimKpi::Compute(Input, Baseline.GetEvents());

	for (const bool bDuringWork : { true, false })
	{
		FCELLOSimCore Sim(Input);
		if (bDuringWork)
		{
			while (!Sim.IsSettled() && Sim.GetTime() < FirstIn->Time + 60.0)
			{
				Sim.Step();
			}
		}
		TestFalse(TEXT("Unknown cell rejected"), Sim.DelayCellWork(TEXT("NOPE-01"), Extra));
		TestFalse(TEXT("Zero delay rejected"), Sim.DelayCellWork(CellId, 0.0));
		TestFalse(TEXT("NaN delay rejected"), Sim.DelayCellWork(CellId, std::numeric_limits<double>::quiet_NaN()));
		TestFalse(TEXT("Infinite delay rejected"), Sim.DelayCellWork(CellId, std::numeric_limits<double>::infinity()));
		TestTrue(TEXT("Delay accepted"), Sim.DelayCellWork(CellId, Extra, TEXT("TEST")));
		TestTrue(TEXT("Delayed run completes"), Sim.RunToEnd());
		const TArray<FCELLOSimEvent>& Events = Sim.GetEvents();
		const FCELLOSimEvent* Out = Events.FindByPredicate(IsCellOut);
		const FCELLOSimEvent* In = Events.FindByPredicate(IsCellIn);
		TestTrue(TEXT("Work ends later by the delay"), Out && Out->Time == FirstOut->Time + Extra);
		TestTrue(TEXT("Planned work time unchanged"), In && In->DurationSec == FirstIn->DurationSec);
		int32 Delayed = 0;
		for (const FCELLOSimEvent& Event : Events)
		{
			if (Event.Kind == TEXT("vehicle.workDelayed"))
			{
				++Delayed;
				TestEqual(TEXT("Delay event cell"), Event.CellId, CellId);
				TestEqual(TEXT("Delay event seconds"), Event.DurationSec, Extra);
				TestEqual(TEXT("Delay event source"), Event.Rule, FString(TEXT("TEST")));
				TestEqual(TEXT("Delay event time"), Event.Time, bDuringWork ? FirstIn->Time + 60.0 : FirstIn->Time, Input.StepSec);
			}
		}
		TestEqual(TEXT("One delay event"), Delayed, 1);
		TestEqual(TEXT("Only the delay event added"), Events.Num(), Baseline.GetEvents().Num() + 1);
		const FCELLOSimKpi Kpi = CELLOSimKpi::Compute(Input, Events);
		TestEqual(TEXT("Vehicle completed"), Kpi.Completed, 1);
		TestEqual(TEXT("Makespan includes the delay"), Kpi.MakespanSec, NormalKpi.MakespanSec + Extra, 1e-6);
	}
	return true;
}

bool FCELLOSimWorkDelayInputTest::RunTest(const FString& Parameters)
{
	FString CellId;
	double At = -1.0, Extra = -1.0;
	TestTrue(TEXT("Valid delay"), CELLOSimLoader::ParseWorkDelay(TEXT(" TRIM-01@12600.5+600 "), CellId, At, Extra));
	TestEqual(TEXT("Cell"), CellId, FString(TEXT("TRIM-01")));
	TestEqual(TEXT("Time"), At, 12600.5);
	TestEqual(TEXT("Extra"), Extra, 600.0);

	const FString Huge = FString::ChrN(400, TEXT('9')); // double로 읽으면 무한대가 된다
	const FString Bad[] = { TEXT("TRIM-01@oops+600"), TEXT("TRIM-01@900+oops"), TEXT("TRIM-01@900s+600"), TEXT("TRIM-01@900+600x"),
		TEXT("TRIM-01@+600"), TEXT("TRIM-01@900+"), TEXT("TRIM-01@nan+600"), TEXT("TRIM-01@900+nan"), TEXT("TRIM-01@900+inf"),
		TEXT("TRIM-01@-5+600"), TEXT("TRIM-01@900+0"), TEXT("TRIM-01@900+-60"), TEXT("@900+600"), TEXT("TRIM-01@900"), TEXT("TRIM-01"), FString(),
		TEXT("TRIM-01@900+") + Huge, TEXT("TRIM-01@") + Huge + TEXT("+600") };
	for (const FString& Text : Bad)
	{
		TestFalse(FString::Printf(TEXT("Rejected: %s"), *Text.Left(40)), CELLOSimLoader::ParseWorkDelay(Text, CellId, At, Extra));
	}
	return true;
}

#endif
