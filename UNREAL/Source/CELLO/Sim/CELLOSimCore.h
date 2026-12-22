// 공장 1개의 시뮬레이션. 규칙은 docs/07_Unreal_시뮬레이션_상세설계.md 참고.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "CELLOSimTypes.h"
#include "CELLOSimRoutes.h"
#include "CELLOSimTraffic.h"
#include "CELLOSimStrategy.h"

class FCELLOSimCore : private ICELLOSimStrategyView
{
public:
	explicit FCELLOSimCore(const FCELLOSimInput& InInput);

	/** 한 스텝(StepSec) 진행한다. */
	void Step();

	/** 모든 차가 끝날 때까지 진행한다. MaxTime 안에 못 끝나면 false. */
	bool RunToEnd(double MaxTime = 7.0 * 24.0 * 3600.0);

	// ---- 완료 확인 (Input.bExternalCompletion일 때) ----
	// 확정되지 않은 일을 코어가 앞질러 정하지 않게 한다. 도착·복귀 시각이 되면 코어는 그 시각에서 멈추고(IsHolding),
	// 바깥이 "실제로 끝났다(실제 시각)"를 알려 주면 그 시각부터 후속 일(작업 시작, 다음 투입 등)을 진행한다.
	// 사건(GetEvents)에는 확인된 일만 들어간다. 아직 일어나지 않은 일의 예상은 GetInFlight로 따로 본다.
	struct FInFlight
	{
		/** "move"(셀로 이동), "work"(셀 작업), "return"(빈 AGV 복귀) */
		FString Kind;
		FString VehicleId;
		FString AgvId;
		/** 계산상 끝나는 시각(예상). 연출용이며 실적이 아니다. */
		double DueTime = 0.0;
		/** 이미 DueTime이 되어 코어가 확인을 기다리는 중 */
		bool bAwaiting = false;
		/** 늦어진다고 알려 왔다(ReportBlocked). 끝난 것이 아니며, 코어는 이 일만 기다리고 시간은 계속 보낸다. */
		bool bBlocked = false;
	};
	TArray<FInFlight> GetInFlight() const;
	/** 확인을 기다리느라 코어가 멈춰 있다. Step을 불러도 시간이 가지 않는다. 막혔다고 알린 일은 기다리지 않는다. */
	bool IsHolding() const;
	/**
	 * 진행 중인 일(FInFlight의 Kind와 차량 또는 AGV 이름)이 막혀 예정보다 늦어진다고 알린다. 끝났다는 뜻이 아니다.
	 * 그 차와 자리는 그대로 묶어 두고 나머지 공장의 시간만 다시 보낸다. 실제로 끝나면 Confirm 함수로 알려야 한다.
	 * 해당하는 일이 없거나 이미 끝났다고 확인했으면 false. 여러 번 불러도 된다.
	 */
	bool ReportBlocked(const FString& Kind, const FString& Id);
	/** 차량 VehicleId의 이동이 ActualTime에 끝났다. 예상보다 이르면 예상 시각으로 본다. 해당 이동이 없으면 false. */
	bool ConfirmArrival(const FString& VehicleId, double ActualTime);
	/** 빈 AGV(AGV-01 …)의 복귀가 ActualTime에 끝났다. */
	bool ConfirmReturn(const FString& AgvId, double ActualTime);
	/** 차량 VehicleId의 셀 작업(팔 동작)이 ActualTime에 끝났다. 작업 중이 아니면 false. */
	bool ConfirmWorkDone(const FString& VehicleId, double ActualTime);

	bool IsFinished() const;
	/** 모든 차가 끝났고 빈 AGV도 모두 복귀했다. 더 진행할 일이 없다. */
	bool IsSettled() const;
	double GetTime() const { return Now; }
	const TArray<FCELLOSimEvent>& GetEvents() const { return Events; }
	TArray<double> GetRouteOffsets(const TArray<FString>& Path) const { return Routes.PathOffsets(Path); }

private:
	enum class EState : uint8 { Pending, WaitingMove, Moving, Queued, Setup, Working, Blocked, Done };

	struct FVehicle
	{
		FCELLOSimVehicleOrder Order;
		EState State = EState::Pending;
		int32 ProcessIndex = 0;
		int32 Cell = INDEX_NONE;
		int32 Target = INDEX_NONE;
		int32 Agv = INDEX_NONE;
		/** 이동·셋업·작업이 끝나는 시각. 대기 중이면 도착 시각. */
		double Time = 0.0;
		double BlockedSince = 0.0;
		bool bReportedReleaseWait = false;
		/** 바깥이 이동 완료를 확인했다(bExternalCompletion). */
		bool bArrivalConfirmed = false;
		/** 바깥이 작업 완료를 확인했다(bExternalCompletion). */
		bool bWorkConfirmed = false;
		/** 지금 하는 이동이나 작업이 막혔다고 바깥이 알렸다. */
		bool bBlockedReported = false;
	};

	struct FCell
	{
		FCELLOSimCellDef Def;
		FString LastModel;
		int32 Current = INDEX_NONE;
		/** 이 셀 자리를 차지한 차. 이동 중인 예약분 포함. */
		TArray<int32> Reserved;
		/** 이 셀에 배정한 작업시간 누적(BALANCE용). 전략이 있을 때만 쓴다. */
		double AssignedWork = 0.0;
		/** v0.4: 배정 대수와 배정한 셋업 시간 누적 */
		int32 AssignedCount = 0;
		double AssignedSetup = 0.0;
	};

	struct FAgv
	{
		struct FTrip
		{
			int32 VehicleIndex = INDEX_NONE;
			int32 Target = INDEX_NONE;
			double Departure = 0.0;
			double Duration = 0.0;
			double Wait = 0.0;
			FString Route;
			double Distance = 0.0;
		};
		TOptional<FTrip> PendingTrip;
		double FreeSince = 0.0;
		bool bReturning = false;
		bool bFree = true;
		bool bReturnConfirmed = false;
		/** 복귀가 막혔다고 바깥이 알렸다. */
		bool bBlockedReported = false;
	};

	void ReturnAgvs();
	void DepartReadyAgvs();
	void FinishWork();
	void MoveBlocked();
	void Arrive();
	void StartWork();
	void Release();

	int32 SelectCell(const FVehicle& Vehicle, FString& OutRule);

	// ---- 전략 기반 의사결정 (bHasStrategy일 때만 쓴다. 규칙은 docs/09, Java PlanSim과 같은 식) ----
	void ReleaseByStrategy();
	int32 SelectCellByStrategy(const FVehicle& Vehicle, FString& OutRule);
	/** 셀이 비었을 때 대기열에서 시작할 차량. 대기열이 비면 INDEX_NONE. */
	int32 PickQueuedByStrategy(int32 CellIndex);
	FCELLOSimCandidate MakeCandidate(int32 VehicleIndex, int32 CellIndex) const;
	/** {셀이 비기까지 예상 대기(내 셋업 제외), 내 셋업}. */
	void WaitAndSetup(const FCell& Cell, const FString& Model, double& OutWait, double& OutSetup) const;
	/** 작업 중인 차의 남은 시간. 막혔다고 알린 작업은 예정 시각을 지날 수 있어 0 아래로 내려가지 않게 한다. */
	double RemainingWork(const FVehicle& Vehicle) const;
	double SlackOf(int32 VehicleIndex) const;
	int32 ActiveCount() const;
	bool IsRequired(int32 VehicleIndex) const;
	void FindBottleneck();
	/** v0.5 병목 계획. 병목 셀이 2개가 아니거나 두 셀의 셋업이 다르면 nullptr(Java PlanSim.buildPlan) */
	TSharedPtr<FCELLOSimBottleneckPlan> BuildPlan() const;
	/** 종류 FromType 셀(비어 있으면 입고)에서 종류 ToType 셀로 가는 가장 짧은 이동 시간 */
	double MinMoveTime(const FString& FromType, const FString& ToType) const;
	/** v0.4 납기 보호: 투입 대기 차량 중 병목 기준 예상 완료 + margin이 납기를 넘는 차량(docs/14 §2.2, Java PlanSim.dueRisk) */
	TSet<int32> DueRisk(const TArray<int32>& Pending, double Margin) const;
	void Assign(const FCELLOSimCandidate& Candidate);

	// ICELLOSimStrategyView
	virtual double NowSec() const override { return Now; }
	virtual FString BottleneckType() const override { return Bottleneck; }
	virtual int32 InFlowAt(const FString& Type) const override;
	virtual int32 CapacityAt(const FString& Type) const override;
	virtual double SlackNow(int32 Vehicle) const override { return SlackOf(Vehicle); }
	virtual FString ModelOf(int32 Vehicle) const override { return Vehicles[Vehicle].Order.Model; }
	virtual int32 BottleneckCells() const override;
	virtual double BottleneckSetup(const FString& FromModel, const FString& ToModel) const override;
	double ExpectedWait(const FCell& Cell, const FString& Model) const;
	double SetupTime(const FCell& Cell, const FString& FromModel, const FString& ToModel) const;
	/** 차종과 옵션을 반영한 작업 시간(초). */
	double WorkTime(const FVehicle& Vehicle, const FString& CellType) const;
	bool HasRoom(int32 CellIndex) const;
	int32 FindFreeAgv() const;
	/** 셀 FromCell(INDEX_NONE이면 입고)에서 ToCell(INDEX_NONE이면 입고)까지. 길 표가 없으면 고정 이동 시간. */
	double MoveTime(int32 FromCell, int32 ToCell, FString* OutRoute = nullptr, double* OutDistance = nullptr) const;
	double RouteDistance(int32 FromCell, int32 ToCell) const;
	FString PointOf(int32 CellIndex) const;
	void BeginMove(int32 VehicleIndex, int32 CellIndex);
	void ScheduleTrip(int32 VehicleIndex, int32 Target);
	void DepartTrip(int32 AgvIndex);
	void BeginWork(int32 VehicleIndex);
	void LeaveCell(int32 VehicleIndex);
	FCELLOSimEvent& AddEvent(const TCHAR* Kind, const FVehicle* Vehicle, int32 CellIndex, int32 AgvIndex, const FString& Rule = FString(), const FString& Route = FString(), double Distance = 0.0);
	FString CellName(int32 CellIndex) const;
	static FString AgvName(int32 AgvIndex);

	FCELLOSimInput Input;
	TArray<FVehicle> Vehicles;
	TArray<FCell> Cells;
	TArray<FAgv> Agvs;
	TArray<FCELLOSimEvent> Events;
	FRandomStream Random;
	FCELLOSimRoutes Routes;
	FCELLOSimTraffic Traffic;
	FString EntryPoint;
	TMap<FString, FString> CellPoint;
	double Now = 0.0;
	TSharedPtr<FCELLOSimStrategy> Strategy;
	FString Bottleneck;
};
