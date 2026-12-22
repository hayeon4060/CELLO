// 예외 상황 시험. 화면처럼 "실제 시각이 되어야" 완료를 알리는 구동기로 코어를 돌린다.
//  CELLO.Sim.Exception.ZeroDelay      구동기 점검: 지연이 없으면 코어 단독 실행과 사건이 같다
//  CELLO.Sim.Exception.LocalDelay     차 한 대가 늦어도 다른 셀의 완료는 바로 처리된다
//  CELLO.Sim.Exception.DependentBlock 다른 차가 셀에 들어가야 풀리는 막힘에서도 전 차량이 끝난다
//  CELLO.Sim.Exception.NotArrived     아직 오지 않은 차를 도착으로 기록하거나 그 차의 셀 작업을 시작하지 않는다
//  CELLO.Sim.Exception.LostConfirm    도착 알림 하나가 영영 오지 않아도 나머지 차량은 끝난다
//  CELLO.Sim.Exception.BufferCombo    버퍼 0, 1, 2칸과 여러 지연이 겹쳐도 전 차량이 끝난다
// Feedback, A4 시험의 구동기는 늦은 시각을 코어에 바로 알려 주어, 확인을 기다리는 동안 코어 전체가 멈추는 영향이 드러나지 않는다.
// 지연과 막힘은 시험용으로 주입한 값이다. 실제 FactoryRun 실행이 아니다.
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimExport.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CELLOSimException
{
	constexpr double Never = 1.0e18;
	/** FactoryRun이 멈춘 차를 도착으로 알리기까지 기다리는 시간(초) */
	constexpr double OverdueSec = 5.0;
	/** 이만큼 새 사건이 없으면 교착으로 본다(초). 가장 긴 작업보다 충분히 길다. */
	constexpr double StallSec = 20000.0;
	/** 막던 차가 셀에 들어간 뒤 뒤차가 도착하기까지(초). 12/22 SETUP 실행에서 본 값이다. */
	constexpr double ClearSec = 94.0;

	/** 예정 시각이 지났는데 멈춰 있는 차를 어떻게 알리나 */
	enum class EOverdue : uint8
	{
		/** 알리지 않는다. 실제로 도착했을 때만 알린다. */
		Wait,
		/** 지금 FactoryRun처럼 5초 뒤 도착으로 알린다. */
		ReportArrival
	};

	/** 주입할 이상. 차 한 대의 이동 하나에만 건다. */
	enum class EFault : uint8 { None, Delay, Dependent, Lost };

	struct FOptions
	{
		EFault Fault = EFault::None;
		EOverdue Overdue = EOverdue::Wait;
		double FaultSec = 0.0;
		/** 이동 3대 중 1대 +120초, 작업 4건 중 1건 +180초, 복귀 +60초 */
		bool bCombo = false;
	};

	struct FResult
	{
		bool bSettled = false;
		int32 Completed = 0;
		int32 DoubleOccupied = 0;
		FString FaultVehicle;
		/** 이상이 없는 차의 작업이 실제로 끝난 뒤 코어가 처리하기까지 가장 오래 걸린 시간 */
		double MaxLag = 0.0;
		/** 실제로 오지 않은 차의 셀 작업(셋업 포함)을 시작한 횟수 */
		int32 StartedBeforeArrival = 0;
		/** 실제로 오지 않은 차를 도착한 것으로 기록한 횟수 */
		int32 FalseArrivals = 0;
	};

	bool Load(const TCHAR* StrategyId, int32 Buffer, bool bExternal, FCELLOSimInput& Input, FString& Error)
	{
		const FString Data = FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"));
		const FString Spec = FString::Printf(TEXT("{\"strategyId\":\"%s\",\"ruleSetVersion\":\"0.5.0-draft\",\"params\":{}}"), StrategyId);
		if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(Data, TEXT("common_60")), Input, Error)
			|| !CELLOSimLoader::ApplyOverrides(Input, 12, Buffer, FPaths::Combine(Data, TEXT("map_hong_factoryrun")), 40.0, Error)
			|| !CELLOSimLoader::SetStrategy(Input, Spec, Error))
		{
			return false;
		}
		Input.bExternalCompletion = bExternal;
		return true;
	}

	/** 화면을 대신한다. 1초씩 흐르는 실제 시각 Wall이 되어야 도착·작업·복귀를 알린다. */
	class FDriver
	{
	public:
		FDriver(FCELLOSimCore& InCore, const FOptions& InOptions) : Core(InCore), Options(InOptions) {}

		FResult Run()
		{
			double LastEventWall = 0.0;
			for (Wall = 0.0; !Core.IsSettled() && Wall - LastEventWall < StallSec; Wall += 1.0)
			{
				if (!Confirm() && Core.IsHolding())
				{
					// 새로 알린 것이 없으면 코어는 그대로 멈춰 있다.
					continue;
				}
				while (!Core.IsSettled() && Core.GetTime() <= Wall)
				{
					Core.Step();
					if (Core.IsHolding())
					{
						break;
					}
				}
				if (ReadEvents())
				{
					LastEventWall = Wall;
					// 이동·작업·복귀는 모두 사건과 함께 시작한다.
					Watch();
				}
			}
			Result.bSettled = Core.IsSettled();
			return Result;
		}

	private:
		struct FJob
		{
			FString Kind;
			FString Id;
			double StartWall = 0.0;
			double Duration = 0.0;
			bool bConfirmed = false;
		};

		/** 이 일이 실제로 끝나는 시각. 작업은 차가 실제로 온 뒤에 시작한다. */
		double ActualEnd(const FJob& Job) const
		{
			if (Job.Kind == TEXT("move"))
			{
				return ArriveWall.FindRef(Job.Id);
			}
			const double Start = Job.Kind == TEXT("work") ? FMath::Max(Job.StartWall, ArriveWall.FindRef(Job.Id)) : Job.StartWall;
			return Start + Job.Duration;
		}

		bool Send(const FJob& Job)
		{
			if (Job.Kind == TEXT("move"))
			{
				return Core.ConfirmArrival(Job.Id, Wall);
			}
			return Job.Kind == TEXT("work") ? Core.ConfirmWorkDone(Job.Id, Wall) : Core.ConfirmReturn(Job.Id, Wall);
		}

		/** 끝난 일을 코어에 알린다. 하나라도 받아들여졌으면 true. */
		bool Confirm()
		{
			bool bAny = false;
			for (TPair<FString, FJob>& Pair : Jobs)
			{
				FJob& Job = Pair.Value;
				if (Job.bConfirmed)
				{
					continue;
				}
				const bool bOverdue = Options.Overdue == EOverdue::ReportArrival && Job.Kind == TEXT("move")
					&& Job.Id == Result.FaultVehicle && Wall >= Job.StartWall + Job.Duration + OverdueSec;
				if (ActualEnd(Job) <= Wall || bOverdue)
				{
					Job.bConfirmed = Send(Job);
					bAny |= Job.bConfirmed;
				}
			}
			return bAny;
		}

		bool ReadEvents()
		{
			const TArray<FCELLOSimEvent>& Events = Core.GetEvents();
			const bool bAny = NextEvent < Events.Num();
			for (; NextEvent < Events.Num(); ++NextEvent)
			{
				const FCELLOSimEvent& Event = Events[NextEvent];
				if (Event.Kind == TEXT("agv.depart"))
				{
					Target.Add(Event.VehicleId, Event.CellId);
				}
				else if (Event.Kind == TEXT("agv.arrive"))
				{
					Queued.Add(Event.VehicleId, Event.CellId);
					Result.FalseArrivals += ArriveWall.FindRef(Event.VehicleId) > Wall ? 1 : 0;
				}
				else if (Event.Kind == TEXT("vehicle.setup") || Event.Kind == TEXT("vehicle.cellIn"))
				{
					// 셋업이 있으면 vehicle.setup이 먼저 나오므로 대기열에서 처음 빠질 때만 센다.
					if (Queued.Remove(Event.VehicleId) > 0 && ArriveWall.FindRef(Event.VehicleId) > Wall)
					{
						++Result.StartedBeforeArrival;
					}
					if (Event.Kind == TEXT("vehicle.cellIn"))
					{
						Result.DoubleOccupied += Occupant.Contains(Event.CellId) ? 1 : 0;
						Occupant.Add(Event.CellId, Event.VehicleId);
						if (Event.VehicleId == Blocker)
						{
							ArriveWall.Add(Result.FaultVehicle, Wall + ClearSec);
							Blocker.Reset();
						}
					}
				}
				else if (Event.Kind == TEXT("vehicle.cellOut"))
				{
					Occupant.Remove(Event.CellId);
					const FJob* Job = Jobs.Find(TEXT("work/") + Event.VehicleId);
					if (Job && Event.VehicleId != Result.FaultVehicle)
					{
						Result.MaxLag = FMath::Max(Result.MaxLag, Wall - ActualEnd(*Job));
					}
				}
				else if (Event.Kind == TEXT("vehicle.completed"))
				{
					++Result.Completed;
				}
			}
			return bAny;
		}

		/** 코어가 새로 시작시킨 일을 실제 시각 기준으로 적어 둔다. */
		void Watch()
		{
			for (const FCELLOSimCore::FInFlight& Item : Core.GetInFlight())
			{
				const FString Id = Item.Kind == TEXT("return") ? Item.AgvId : Item.VehicleId;
				const FString Key = Item.Kind + TEXT("/") + Id;
				const FJob* Known = Jobs.Find(Key);
				if (Known && !Known->bConfirmed)
				{
					continue;
				}
				FJob Job;
				Job.Kind = Item.Kind;
				Job.Id = Id;
				Job.StartWall = Wall;
				// 코어 시계는 이번 초의 일을 마치고 다음 초로 넘어가 있을 수 있다.
				Job.Duration = Item.DueTime - FMath::Min(Core.GetTime(), Wall);
				if (Options.bCombo)
				{
					Job.Duration += ComboDelay(Item.Kind);
				}
				if (Item.Kind == TEXT("move"))
				{
					ArriveWall.Add(Id, Wall + Job.Duration);
					Inject(Id);
				}
				Jobs.Add(Key, Job);
			}
		}

		double ComboDelay(const FString& Kind)
		{
			if (Kind == TEXT("move"))
			{
				return (ComboMoves++ % 3) == 0 ? 120.0 : 0.0;
			}
			if (Kind == TEXT("work"))
			{
				return (ComboWorks++ % 4) == 0 ? 180.0 : 0.0;
			}
			return 60.0;
		}

		/** 공장이 다 찬 뒤 MRG로 가는 이동 하나에 이상을 건다. */
		void Inject(const FString& VehicleId)
		{
			const FString To = Target.FindRef(VehicleId);
			if (Options.Fault == EFault::None || !Result.FaultVehicle.IsEmpty() || ++Moves <= 100 || !To.Contains(TEXT("MRG")))
			{
				return;
			}
			if (Options.Fault == EFault::Dependent)
			{
				// 옆 MRG 셀 앞에서 기다리는 차가 길을 막는다. 그 차가 셀에 들어가야 풀린다.
				for (const TPair<FString, FString>& Pair : Queued)
				{
					if (Pair.Value.Contains(TEXT("MRG")) && Pair.Value != To)
					{
						Blocker = Pair.Key;
						break;
					}
				}
				if (Blocker.IsEmpty())
				{
					return;
				}
			}
			Result.FaultVehicle = VehicleId;
			ArriveWall.Add(VehicleId, Options.Fault == EFault::Delay ? ArriveWall.FindRef(VehicleId) + Options.FaultSec : Never);
		}

		FCELLOSimCore& Core;
		FOptions Options;
		FResult Result;
		double Wall = 0.0;
		int32 NextEvent = 0;
		int32 Moves = 0;
		int32 ComboMoves = 0;
		int32 ComboWorks = 0;
		FString Blocker;
		TMap<FString, FJob> Jobs;
		TMap<FString, double> ArriveWall;
		TMap<FString, FString> Target;
		TMap<FString, FString> Queued;
		TMap<FString, FString> Occupant;
	};

	const TArray<const TCHAR*> Strategies = { TEXT("FIFO"), TEXT("SLACK"), TEXT("SETUP"), TEXT("BALANCE"), TEXT("MAKESPAN") };

	/** 다섯 전략을 같은 조건으로 돌려 하나씩 넘긴다. */
	void ForEachStrategy(FAutomationTestBase& Test, int32 Buffer, const FOptions& Options, TFunctionRef<void(const FString&, const FCELLOSimInput&, const FResult&)> Visit)
	{
		for (const TCHAR* StrategyId : Strategies)
		{
			FCELLOSimInput Input;
			FString Error;
			if (!Load(StrategyId, Buffer, true, Input, Error))
			{
				Test.AddError(Error);
				continue;
			}
			FCELLOSimCore Core(Input);
			const FResult Result = FDriver(Core, Options).Run();
			if (Options.Fault != EFault::None)
			{
				Test.TestFalse(FString::Printf(TEXT("%s: 이상을 주입했음"), StrategyId), Result.FaultVehicle.IsEmpty());
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 셀 이중 점유 없음"), StrategyId), Result.DoubleOccupied, 0);
			Visit(StrategyId, Input, Result);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionZeroDelayTest, "CELLO.Sim.Exception.ZeroDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionZeroDelayTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	for (const TCHAR* StrategyId : Strategies)
	{
		FCELLOSimInput Plain;
		FCELLOSimInput Driven;
		FString Error;
		if (!Load(StrategyId, 3, false, Plain, Error) || !Load(StrategyId, 3, true, Driven, Error))
		{
			AddError(Error);
			continue;
		}
		FCELLOSimCore Expected(Plain);
		TestTrue(FString::Printf(TEXT("%s: 단독 실행이 끝남"), StrategyId), Expected.RunToEnd());
		FCELLOSimCore Actual(Driven);
		TestTrue(FString::Printf(TEXT("%s: 구동 실행이 끝남"), StrategyId), FDriver(Actual, FOptions()).Run().bSettled);
		const TArray<FString> Differences = CELLOSimExport::Compare(Expected.GetEvents(), Actual.GetEvents());
		TestEqual(FString::Printf(TEXT("%s: 단독 실행과 다른 사건"), StrategyId), Differences.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionLocalDelayTest, "CELLO.Sim.Exception.LocalDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionLocalDelayTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	FOptions Options;
	Options.Fault = EFault::Delay;
	Options.FaultSec = 900.0;
	ForEachStrategy(*this, 3, Options, [this](const FString& Name, const FCELLOSimInput& Input, const FResult& Result)
	{
		TestEqual(Name + TEXT(": 전 차량 완료"), Result.Completed, Input.Vehicles.Num());
		TestTrue(FString::Printf(TEXT("%s: 다른 셀의 완료를 10초 안에 처리함(가장 늦은 처리 %.0f초)"), *Name, Result.MaxLag), Result.MaxLag <= 10.0);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionDependentBlockTest, "CELLO.Sim.Exception.DependentBlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionDependentBlockTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	FOptions Options;
	Options.Fault = EFault::Dependent;
	ForEachStrategy(*this, 3, Options, [this](const FString& Name, const FCELLOSimInput& Input, const FResult& Result)
	{
		TestTrue(FString::Printf(TEXT("%s: 교착 없이 끝남(완료 %d/%d대)"), *Name, Result.Completed, Input.Vehicles.Num()), Result.bSettled && Result.Completed == Input.Vehicles.Num());
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionNotArrivedTest, "CELLO.Sim.Exception.NotArrived",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionNotArrivedTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	FOptions Options;
	Options.Fault = EFault::Dependent;
	Options.Overdue = EOverdue::ReportArrival;
	ForEachStrategy(*this, 3, Options, [this](const FString& Name, const FCELLOSimInput& Input, const FResult& Result)
	{
		TestEqual(Name + TEXT(": 전 차량 완료"), Result.Completed, Input.Vehicles.Num());
		TestEqual(Name + TEXT(": 오지 않은 차를 도착으로 기록한 횟수"), Result.FalseArrivals, 0);
		TestEqual(Name + TEXT(": 오지 않은 차의 작업을 시작한 횟수"), Result.StartedBeforeArrival, 0);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionLostConfirmTest, "CELLO.Sim.Exception.LostConfirm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionLostConfirmTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	FOptions Options;
	Options.Fault = EFault::Lost;
	ForEachStrategy(*this, 3, Options, [this](const FString& Name, const FCELLOSimInput& Input, const FResult& Result)
	{
		TestEqual(Name + TEXT(": 나머지 차량 완료"), Result.Completed, Input.Vehicles.Num() - 1);
		AddInfo(FString::Printf(TEXT("%s: 완료 %d/%d대"), *Name, Result.Completed, Input.Vehicles.Num()));
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLOSimExceptionBufferComboTest, "CELLO.Sim.Exception.BufferCombo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLOSimExceptionBufferComboTest::RunTest(const FString& Parameters)
{
	using namespace CELLOSimException;
	FOptions Options;
	Options.bCombo = true;
	for (const int32 Buffer : { 0, 1, 2 })
	{
		ForEachStrategy(*this, Buffer, Options, [this, Buffer](const FString& Name, const FCELLOSimInput& Input, const FResult& Result)
		{
			TestTrue(FString::Printf(TEXT("버퍼 %d %s: 교착 없이 끝남(완료 %d/%d대)"), Buffer, *Name, Result.Completed, Input.Vehicles.Num()), Result.bSettled && Result.Completed == Input.Vehicles.Num());
		});
	}
	return true;
}

#endif
