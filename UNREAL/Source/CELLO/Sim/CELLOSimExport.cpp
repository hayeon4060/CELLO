#include "CELLOSimExport.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	void SetIfNotEmpty(FJsonObject& Object, const TCHAR* Field, const FString& Value)
	{
		if (!Value.IsEmpty())
		{
			Object.SetStringField(Field, Value);
		}
	}

	// 비교에 쓰는 한 줄 설명. 시각은 소수 셋째 자리까지.
	FString Describe(const FCELLOSimEvent& Event)
	{
		FString Text = FString::Printf(TEXT("t=%.3f %s"), Event.Time, *Event.Kind);
		auto Add = [&Text](const TCHAR* Name, const FString& Value)
		{
			if (!Value.IsEmpty())
			{
				Text += FString::Printf(TEXT(" %s=%s"), Name, *Value);
			}
		};
		Add(TEXT("vehicle"), Event.VehicleId);
		Add(TEXT("agv"), Event.AgvId);
		Add(TEXT("cell"), Event.CellId);
		Add(TEXT("rule"), Event.Rule);
		Add(TEXT("from"), Event.From);
		Add(TEXT("to"), Event.To);
		Add(TEXT("fromModel"), Event.FromModel);
		Add(TEXT("toModel"), Event.ToModel);
		if (Event.DurationSec > 0.0)
		{
			Text += FString::Printf(TEXT(" durationSec=%.3f"), Event.DurationSec);
		}
		if (Event.DueSec >= 0.0)
		{
			Text += FString::Printf(TEXT(" dueSec=%.3f marginSec=%.3f"), Event.DueSec, Event.MarginSec);
		}
		return Text;
	}

	TMap<FString, TArray<FString>> Group(const TArray<FCELLOSimEvent>& Events)
	{
		TArray<const FCELLOSimEvent*> Sorted;
		for (const FCELLOSimEvent& Event : Events)
		{
			Sorted.Add(&Event);
		}
		Sorted.StableSort([](const FCELLOSimEvent& A, const FCELLOSimEvent& B)
		{
			return A.Time != B.Time ? A.Time < B.Time : A.Kind < B.Kind;
		});

		TMap<FString, TArray<FString>> Result;
		for (const FCELLOSimEvent* Event : Sorted)
		{
			const FString Key = !Event->VehicleId.IsEmpty() ? Event->VehicleId : (!Event->AgvId.IsEmpty() ? Event->AgvId : FString(TEXT("(전체)")));
			Result.FindOrAdd(Key).Add(Describe(*Event));
		}
		return Result;
	}
}

TArray<TSharedPtr<FJsonValue>> CELLOSimExport::EventValues(TConstArrayView<FCELLOSimEvent> Events)
{
	TArray<TSharedPtr<FJsonValue>> Items;
	for (const FCELLOSimEvent& Event : Events)
	{
		const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetNumberField(TEXT("t"), Event.Time);
		Item->SetStringField(TEXT("kind"), Event.Kind);
		SetIfNotEmpty(*Item, TEXT("vehicleId"), Event.VehicleId);
		SetIfNotEmpty(*Item, TEXT("agvId"), Event.AgvId);
		SetIfNotEmpty(*Item, TEXT("cellId"), Event.CellId);
		SetIfNotEmpty(*Item, TEXT("rule"), Event.Rule);
		SetIfNotEmpty(*Item, TEXT("from"), Event.From);
		SetIfNotEmpty(*Item, TEXT("to"), Event.To);
		SetIfNotEmpty(*Item, TEXT("fromModel"), Event.FromModel);
		SetIfNotEmpty(*Item, TEXT("toModel"), Event.ToModel);
		if (Event.DurationSec > 0.0)
		{
			Item->SetNumberField(TEXT("durationSec"), Event.DurationSec);
		}
		if (Event.DueSec >= 0.0)
		{
			Item->SetNumberField(TEXT("dueSec"), Event.DueSec);
			Item->SetNumberField(TEXT("marginSec"), Event.MarginSec);
		}
		SetIfNotEmpty(*Item, TEXT("route"), Event.Route);
		if (Event.Distance > 0.0)
		{
			Item->SetNumberField(TEXT("distanceCm"), Event.Distance);
		}
		Items.Add(MakeShared<FJsonValueObject>(Item));
	}

	return Items;
}

bool CELLOSimExport::Write(const FString& Path, const FString& RunId, const TArray<FCELLOSimEvent>& Events, FString& OutError)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("runId"), RunId);
	Root->SetArrayField(TEXT("events"), EventValues(Events));

	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(Root, Writer) || !FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("결과 파일을 쓸 수 없습니다: %s"), *Path);
		return false;
	}
	return true;
}

bool CELLOSimExport::Read(const FString& Path, TArray<FCELLOSimEvent>& OutEvents, FString& OutError)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		OutError = FString::Printf(TEXT("결과 파일을 읽을 수 없습니다: %s"), *Path);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!Root->TryGetArrayField(TEXT("events"), Items))
	{
		OutError = TEXT("events 배열이 없습니다");
		return false;
	}
	OutEvents.Reset();
	for (const TSharedPtr<FJsonValue>& Value : *Items)
	{
		const TSharedPtr<FJsonObject>& Item = Value->AsObject();
		FCELLOSimEvent& Event = OutEvents.AddDefaulted_GetRef();
		Event.Time = Item->GetNumberField(TEXT("t"));
		Event.Kind = Item->GetStringField(TEXT("kind"));
		Item->TryGetStringField(TEXT("vehicleId"), Event.VehicleId);
		Item->TryGetStringField(TEXT("agvId"), Event.AgvId);
		Item->TryGetStringField(TEXT("cellId"), Event.CellId);
		Item->TryGetStringField(TEXT("rule"), Event.Rule);
		Item->TryGetStringField(TEXT("from"), Event.From);
		Item->TryGetStringField(TEXT("to"), Event.To);
		Item->TryGetStringField(TEXT("fromModel"), Event.FromModel);
		Item->TryGetStringField(TEXT("toModel"), Event.ToModel);
		Item->TryGetNumberField(TEXT("durationSec"), Event.DurationSec);
		Item->TryGetNumberField(TEXT("dueSec"), Event.DueSec);
		Item->TryGetNumberField(TEXT("marginSec"), Event.MarginSec);
		Item->TryGetStringField(TEXT("route"), Event.Route);
		Item->TryGetNumberField(TEXT("distanceCm"), Event.Distance);
	}
	return true;
}

TArray<FString> CELLOSimExport::Compare(const TArray<FCELLOSimEvent>& Expected, const TArray<FCELLOSimEvent>& Actual)
{
	const TMap<FString, TArray<FString>> A = Group(Expected);
	const TMap<FString, TArray<FString>> B = Group(Actual);

	TArray<FString> Keys;
	A.GetKeys(Keys);
	for (const TPair<FString, TArray<FString>>& Pair : B)
	{
		Keys.AddUnique(Pair.Key);
	}
	Keys.Sort();

	TArray<FString> Diffs;
	for (const FString& Key : Keys)
	{
		const TArray<FString>* Left = A.Find(Key);
		const TArray<FString>* Right = B.Find(Key);
		if (!Left || !Right)
		{
			Diffs.Add(FString::Printf(TEXT("[%s] %s에만 있음"), *Key, Left ? TEXT("기준 결과") : TEXT("검증 결과")));
			continue;
		}
		const int32 Count = FMath::Min(Left->Num(), Right->Num());
		int32 Index = 0;
		while (Index < Count && (*Left)[Index] == (*Right)[Index])
		{
			++Index;
		}
		if (Index < Count)
		{
			Diffs.Add(FString::Printf(TEXT("[%s] %d번째 사건이 다름\n    기준: %s\n    검증: %s"), *Key, Index + 1, *(*Left)[Index], *(*Right)[Index]));
		}
		else if (Left->Num() != Right->Num())
		{
			Diffs.Add(FString::Printf(TEXT("[%s] 사건 수가 다름 (기준 %d, 검증 %d)"), *Key, Left->Num(), Right->Num()));
		}
	}
	return Diffs;
}

CELLOSimExport::FSummary CELLOSimExport::Summarize(const TArray<FCELLOSimEvent>& Events)
{
	FSummary Summary;
	for (const FCELLOSimEvent& Event : Events)
	{
		if (Event.Kind != TEXT("vehicle.completed"))
		{
			continue;
		}
		++Summary.Completed;
		Summary.EndTime = FMath::Max(Summary.EndTime, Event.Time);
		if (Event.DueSec >= 0.0)
		{
			Summary.MinMarginSec = Summary.WithDue == 0 ? Event.MarginSec : FMath::Min(Summary.MinMarginSec, Event.MarginSec);
			++Summary.WithDue;
			Summary.Late += Event.MarginSec < 0.0 ? 1 : 0;
		}
	}
	return Summary;
}
