// 시뮬레이션 코어의 입력과 출력. 액터·맵과 무관하다.
#pragma once

#include "CoreMinimal.h"

struct FCELLOSimVehicleOrder
{
	FString VehicleId;
	FString Model;
	int32 ReleaseSeq = 0;
	double ReleaseAt = 0.0;
};

struct FCELLOSimCellDef
{
	FString CellId;
	FString Type;
};

/** 지점 표(points.csv)의 한 줄. 종류는 대문자로 맞춘다(INBOUND, OUTBOUND, CELL, WAIT, JUNCTION, LANE, CHARGER). */
struct FCELLOSimPoint
{
	FString Id;
	FString Type;
	FString CellId;
	double X = 0.0;
	double Y = 0.0;
};

/** 길 표(edges.csv)의 한 줄. 한 방향 길이고 거리는 cm. */
struct FCELLOSimEdge
{
	FString From;
	FString To;
	double Distance = 0.0;
};

struct FCELLOSimInput
{
	int32 Seed = 0;
	double StepSec = 1.0;
	TArray<FCELLOSimVehicleOrder> Vehicles;
	TArray<FString> CellRules;
	int32 AgvCount = 0;
	TMap<FString, int32> BufferSize;
	double WorkTimePct = 0.0;

	TArray<FCELLOSimCellDef> Cells;
	TMap<FString, TArray<FString>> ProcessFlow;
	TMap<FString, double> WorkTimeSec;
	TMap<FString, double> SetupTimeSec;
	/** 길 표가 없을 때 쓰는 고정 이동 시간 */
	double TravelTimeSec = 0.0;

	/** 길 표가 있으면 이동 시간을 거리 ÷ 속도로 계산한다. */
	TArray<FCELLOSimPoint> Points;
	TArray<FCELLOSimEdge> Edges;
	double AgvSpeedCmPerSec = 0.0;
};

struct FCELLOSimEvent
{
	double Time = 0.0;
	FString Kind;
	FString VehicleId;
	FString CellId;
	FString AgvId;
	FString Rule;
	/** agv.depart, agv.returnStart의 경로(지점 id를 ">"로 이은 것)와 거리(cm) */
	FString Route;
	double Distance = 0.0;
	/** docs/06 §5의 from/to, 셋업 정보. 입고는 "IN". */
	FString From;
	FString To;
	FString FromModel;
	FString ToModel;
	double DurationSec = 0.0;
};
