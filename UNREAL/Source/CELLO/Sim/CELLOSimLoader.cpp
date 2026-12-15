#include "CELLOSimLoader.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> ReadJson(const FString& Path, FString& OutError)
	{
		FString Text;
		TSharedPtr<FJsonObject> Object;
		if (!FFileHelper::LoadFileToString(Text, *Path)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object))
		{
			OutError = FString::Printf(TEXT("JSON을 읽을 수 없습니다: %s"), *Path);
			return nullptr;
		}
		return Object;
	}

	void ReadNumberMap(const FJsonObject& Root, const TCHAR* Field, TMap<FString, double>& Out)
	{
		for (const auto& Pair : Root.GetObjectField(Field)->Values)
		{
			Out.Add(FString(Pair.Key), Pair.Value->AsNumber());
		}
	}
}

bool CELLOSimLoader::LoadFromDirectory(const FString& Directory, FCELLOSimInput& OutInput, FString& OutError)
{
	const TSharedPtr<FJsonObject> Order = ReadJson(FPaths::Combine(Directory, TEXT("workorder.json")), OutError);
	const TSharedPtr<FJsonObject> Layout = ReadJson(FPaths::Combine(Directory, TEXT("layout.json")), OutError);
	if (!Order || !Layout)
	{
		return false;
	}

	OutInput = FCELLOSimInput();
	OutInput.Seed = static_cast<int32>(Order->GetNumberField(TEXT("seed")));
	OutInput.StepSec = Order->GetNumberField(TEXT("stepSec"));
	OutInput.AgvCount = static_cast<int32>(Order->GetNumberField(TEXT("agvCount")));
	OutInput.WorkTimePct = Order->GetObjectField(TEXT("variation"))->GetNumberField(TEXT("workTimePct"));
	Order->TryGetStringArrayField(TEXT("cellRules"), OutInput.CellRules);

	for (const TSharedPtr<FJsonValue>& Value : Order->GetArrayField(TEXT("vehicles")))
	{
		const TSharedPtr<FJsonObject>& Item = Value->AsObject();
		FCELLOSimVehicleOrder& Vehicle = OutInput.Vehicles.AddDefaulted_GetRef();
		Vehicle.VehicleId = Item->GetStringField(TEXT("vehicleId"));
		Vehicle.Model = Item->GetStringField(TEXT("model"));
		Vehicle.ReleaseSeq = static_cast<int32>(Item->GetNumberField(TEXT("releaseSeq")));
		Vehicle.ReleaseAt = Item->GetNumberField(TEXT("releaseAt"));
	}

	for (const auto& Pair : Order->GetObjectField(TEXT("bufferSize"))->Values)
	{
		OutInput.BufferSize.Add(FString(Pair.Key), static_cast<int32>(Pair.Value->AsNumber()));
	}

	for (const TSharedPtr<FJsonValue>& Value : Layout->GetArrayField(TEXT("cells")))
	{
		const TSharedPtr<FJsonObject>& Item = Value->AsObject();
		OutInput.Cells.Add({ Item->GetStringField(TEXT("cellId")), Item->GetStringField(TEXT("type")) });
	}

	for (const auto& Pair : Layout->GetObjectField(TEXT("processFlow"))->Values)
	{
		TArray<FString>& Flow = OutInput.ProcessFlow.Add(FString(Pair.Key));
		for (const TSharedPtr<FJsonValue>& Step : Pair.Value->AsArray())
		{
			Flow.Add(Step->AsString());
		}
	}

	ReadNumberMap(*Layout, TEXT("workTimeSec"), OutInput.WorkTimeSec);
	ReadNumberMap(*Layout, TEXT("setupTimeSec"), OutInput.SetupTimeSec);
	OutInput.TravelTimeSec = Layout->GetNumberField(TEXT("travelTimeSec"));

	if (OutInput.StepSec <= 0.0 || OutInput.AgvCount <= 0 || OutInput.Vehicles.IsEmpty())
	{
		OutError = TEXT("stepSec, agvCount, vehicles 값을 확인하세요");
		return false;
	}
	return true;
}
