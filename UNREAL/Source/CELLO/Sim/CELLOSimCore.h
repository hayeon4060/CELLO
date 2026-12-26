// 공장 1개의 시뮬레이션. 규칙은 docs/07_Unreal_시뮬레이션_상세설계.md 참고.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "CELLOSimTypes.h"
#include "CELLOSimRoutes.h"
#include "CELLOSimTraffic.h"
#include "CELLOSimStrategy.h"
#include "CELLOSimBottleneckPlan.h"

class FCELLOSimCore : private ICELLOSimStrategyView
{
public:
	/** PlanMemo를 주면 같은 조건의 병목 계획(v0.5 MAKESPAN)을 다시 계산하지 않는다. 생성할 때만 쓴다. */
	explicit FCELLOSimCore(const FCELLOSimInput& InInput, FCELLOSimBottleneckPlan::FMemo* PlanMemo = nullptr);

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
	};
	TArray<FInFlight> GetInFlight() const;
	/** 확인을 기다리느라 코어가 멈춰 있다. Step을 불러도 시간이 가지 않는다. */
	bool IsHolding() const;
	/** 차량 VehicleId의 이동이 ActualTime에 끝났다. 예상보다 이르면 예상 시각으로 본다. 해당 이동이 없으면 false. */
	bool ConfirmArrival(const FString& VehicleId, double ActualTime);
	/** 빈 AGV(AGV-01 …)의 복귀가 ActualTime에 끝났다. */
	bool ConfirmReturn(const FString& AgvId, double ActualTime);
	/** 차량 VehicleId의 셀 작업(팔 동작)이 ActualTime에 끝났다. 작업 중이 아니면 false. */
	bool ConfirmWorkDone(const FString& VehicleId, double ActualTime);

	// ---- 셀 고장·복구 (docs/21) ----
	/**
	 * 셀 상태 변화를 지금 시각에 적용한다. 시나리오·수동 조작·외부 신호가 모두 이 함수를 지난다.
	 * 모르는 셀이거나 이미 그 상태면 아무것도 하지 않고 false.
	 */
	bool ApplyCellStatus(const FCELLOSimCellStatusChange& Change);
	bool IsCellDown(const FString& CellId) const;
	/**
	 * 셀의 작업을 ExtraSec만큼 늘린다(부품 지연, 재작업 같은 상황). 작업 중이면 지금 차의 끝나는 시각을 미루고,
	 * 아니면 그 셀에서 다음에 시작하는 작업에 더한다. 적용할 때 vehicle.workDelayed 사건을 남긴다.
	 * 모르는 셀이거나 ExtraSec가 0 이하면 false.
	 */
	bool DelayCellWork(const FString& CellId, double ExtraSec, const FString& Source = TEXT("MANUAL"));
	/** 스스로 복구할 시각. 고장이 아니거나 복구 신호를 기다리는 중이면 음수. */
	double GetCellRecoverAt(const FString& CellId) const;
	/** 끝나지 못한 이유(고장 난 셀과 거기 묶인 차). 다 끝났으면 빈 문자열. */
	FString DescribeUnfinished() const;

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
		/** 마지막 셀 배정이 누적에 더한 값. 고장으로 배정을 바꿀 때 되돌린다. */
		int32 AssignedCell = INDEX_NONE;
		double AssignedWork = 0.0;
		double AssignedSetup = 0.0;
		bool bReportedRecoveryWait = false;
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
		/** 사용 불가(고장). 하던 작업의 상태(FVehicle::State)와 따로 둔다. */
		bool bDown = false;
		double DownSince = 0.0;
		/** 스스로 복구할 시각. 음수면 복구 신호를 기다린다. */
		double RecoverAt = -1.0;
		/** 사건의 rule에 남기는 신호 출처(예: SIMULATION:TRIM02_60M) */
		FString DownBy;
		/** 다음에 시작하는 작업에 더할 시간(DelayCellWork)과 그 출처 */
		double PendingDelay = 0.0;
		FString DelayBy;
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
	};

	void ReturnAgvs();
	void DepartReadyAgvs();
	void FinishWork();
	void MoveBlocked();
	void Arrive();
	void StartWork();
	void Release();

	/** bIgnoreDown이면 고장을 모른다고 보고 고르기만 한다(배정 누적을 바꾸지 않는다). 고장 때문에 바뀐 배정을 기록하는 데 쓴다. */
	int32 SelectCell(const FVehicle& Vehicle, FString& OutRule, bool bIgnoreDown = false);

	// ---- 셀 고장·복구 ----
	void UpdateCellStatus();
	/** 고장 난 셀을 목적지로 골라 두고 아직 출발하지 않은 차의 셀을 다시 고른다. */
	void ReselectBlocked();
	/** 배정 후보에서 빼야 하는 셀. 같은 종류가 모두 고장이면 빼지 않는다(그중 하나를 골라 복구를 기다린다). */
	bool IsExcluded(int32 CellIndex) const;
	bool HasUsableCell(const FString& Type) const;
	bool IsAnyCellDown() const;
	void ReportRedirect(const FVehicle& Vehicle, int32 WouldBe, int32 Chosen);
	/** 고장 난 셀에서 하던 작업을 Step만큼 미룬다(남은 시간 보존). */
	void HoldDownWork(double Before);
	/** 차가 물리적으로 설 자리가 있는가(고장이어도 셀 앞 대기 칸은 쓸 수 있다) */
	bool HasSpace(int32 CellIndex) const;

	// ---- 전략 기반 의사결정 (bHasStrategy일 때만 쓴다. 규칙은 docs/09, Java PlanSim과 같은 식) ----
	void ReleaseByStrategy();
	int32 SelectCellByStrategy(const FVehicle& Vehicle, FString& OutRule, bool bIgnoreDown);
	/** 셀이 비었을 때 대기열에서 시작할 차량. 대기열이 비면 INDEX_NONE. */
	int32 PickQueuedByStrategy(int32 CellIndex);
	FCELLOSimCandidate MakeCandidate(int32 VehicleIndex, int32 CellIndex) const;
	/** {셀이 비기까지 예상 대기(내 셋업 제외), 내 셋업}. */
	void WaitAndSetup(const FCell& Cell, const FString& Model, double& OutWait, double& OutSetup) const;
	double SlackOf(int32 VehicleIndex) const;
	int32 ActiveCount() const;
	bool IsRequired(int32 VehicleIndex) const;
	void FindBottleneck();
	/** v0.5 병목 계획. 병목 셀이 2개가 아니거나 두 셀의 셋업이 다르면 nullptr(Java PlanSim.buildPlan) */
	TSharedPtr<FCELLOSimBottleneckPlan> BuildPlan(FCELLOSimBottleneckPlan::FMemo* PlanMemo) const;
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
	/** 시각 순으로 정렬한 셀 상태 변화와 다음에 적용할 위치 */
	TArray<FCELLOSimCellStatusChange> StatusChanges;
	int32 NextStatusChange = 0;
	FRandomStream Random;
	FCELLOSimRoutes Routes;
	FCELLOSimTraffic Traffic;
	FString EntryPoint;
	TMap<FString, FString> CellPoint;
	double Now = 0.0;
	TSharedPtr<FCELLOSimStrategy> Strategy;
	FString Bottleneck;
};
