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
	double TravelTimeSec = 0.0;
};

struct FCELLOSimEvent
{
	double Time = 0.0;
	FString Kind;
	FString VehicleId;
	FString CellId;
	FString AgvId;
	FString Rule;
};
