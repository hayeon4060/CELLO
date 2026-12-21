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
	double SlackOf(int32 VehicleIndex) const;
	int32 ActiveCount() const;
	bool IsRequired(int32 VehicleIndex) const;
	void FindBottleneck();

	// ICELLOSimStrategyView
	virtual double NowSec() const override { return Now; }
	virtual FString BottleneckType() const override { return Bottleneck; }
	virtual int32 InFlowAt(const FString& Type) const override;
	virtual int32 CapacityAt(const FString& Type) const override;
	virtual double SlackNow(int32 Vehicle) const override { return SlackOf(Vehicle); }
	virtual FString ModelOf(int32 Vehicle) const override { return Vehicles[Vehicle].Order.Model; }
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
