#include "CELLOSimLoader.h"
#include "CELLOSimStrategy.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "CELLOSimRoutes.h"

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

	bool ReadCsv(const FString& Path, TArray<TArray<FString>>& OutRows, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("CSV를 읽을 수 없습니다: %s"), *Path);
			return false;
		}
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		// 첫 줄은 머리글이다.
		for (int32 Index = 1; Index < Lines.Num(); ++Index)
		{
			if (Lines[Index].TrimStartAndEnd().IsEmpty())
			{
				continue;
			}
			TArray<FString>& Row = OutRows.AddDefaulted_GetRef();
			Lines[Index].ParseIntoArray(Row, TEXT(","), false);
			for (FString& Cell : Row)
			{
				Cell.TrimStartAndEndInline();
			}
		}
		return true;
	}

	bool LoadMap(const FString& Directory, FCELLOSimInput& Input, FString& OutError)
	{
		TArray<TArray<FString>> PointRows, EdgeRows;
		if (!ReadCsv(FPaths::Combine(Directory, TEXT("points.csv")), PointRows, OutError)
			|| !ReadCsv(FPaths::Combine(Directory, TEXT("edges.csv")), EdgeRows, OutError))
		{
			return false;
		}
		for (const TArray<FString>& Row : PointRows)
		{
			if (Row.Num() < 5)
			{
				OutError = TEXT("points.csv는 id,type,cellId,x,y 5열이어야 합니다");
				return false;
			}
			Input.Points.Add({ Row[0], Row[1].ToUpper(), Row[2], FCString::Atod(*Row[3]), FCString::Atod(*Row[4]) });
		}
		for (const TArray<FString>& Row : EdgeRows)
		{
			if (Row.Num() < 3)
			{
				OutError = TEXT("edges.csv는 from,to,distance 3열이어야 합니다");
				return false;
			}
			Input.Edges.Add({ Row[0], Row[1], FCString::Atod(*Row[2]) });
		}

		FCELLOSimRoutes Routes;
		if (!Routes.Build(Input.Points, Input.Edges, OutError))
		{
			return false;
		}

		FString Entry;
		TMap<FString, FString> CellPoint;
		for (const FCELLOSimPoint& Point : Input.Points)
		{
			if (Point.Type == TEXT("INBOUND") && Entry.IsEmpty())
			{
				Entry = Point.Id;
			}
			else if (Point.Type == TEXT("CELL"))
			{
				CellPoint.Add(Point.CellId, Point.Id);
			}
		}
		if (Entry.IsEmpty())
		{
			OutError = TEXT("points.csv에 INBOUND 지점이 없습니다");
			return false;
		}
		// 입고 → 셀, 셀 → 셀, 셀 → 입고가 모두 이어져 있어야 한다.
		double Distance = 0.0;
		for (const FCELLOSimCellDef& Def : Input.Cells)
		{
			const FString* Point = CellPoint.Find(Def.CellId);
			if (!Point)
			{
				OutError = FString::Printf(TEXT("셀 %s의 CELL 지점이 points.csv에 없습니다"), *Def.CellId);
				return false;
			}
			if (!Routes.Find(Entry, *Point, Distance) || !Routes.Find(*Point, Entry, Distance))
			{
				OutError = FString::Printf(TEXT("입고와 셀 %s 사이에 길이 없습니다"), *Def.CellId);
				return false;
			}
			for (const FCELLOSimCellDef& Other : Input.Cells)
			{
				if (!Routes.Find(*Point, CellPoint.FindRef(Other.CellId), Distance))
				{
					OutError = FString::Printf(TEXT("셀 %s에서 셀 %s로 가는 길이 없습니다"), *Def.CellId, *Other.CellId);
					return false;
				}
			}
		}
		return true;
	}

	void ReadNumberMap(const FJsonObject& Root, const TCHAR* Field, TMap<FString, double>& Out)
	{
		for (const auto& Pair : Root.GetObjectField(Field)->Values)
		{
			Out.Add(FString(Pair.Key), Pair.Value->AsNumber());
		}
	}

	FString CanonicalCellType(const FString& Type)
	{
		if (Type == TEXT("TR")) return TEXT("TRIM");
		if (Type == TEXT("CM")) return TEXT("MRG");
		if (Type == TEXT("FX")) return TEXT("FLEX");
		if (Type == TEXT("FN")) return TEXT("FINAL");
		if (Type == TEXT("IN")) return TEXT("INSP");
		return Type;
	}
}

static bool ParseInput(const TSharedPtr<FJsonObject>& Order, const TSharedPtr<FJsonObject>& Layout, const FString& Directory, FCELLOSimInput& OutInput, FString& OutError)
{
	OutInput = FCELLOSimInput();
	OutInput.Seed = static_cast<int32>(Order->GetNumberField(TEXT("seed")));
	OutInput.StepSec = Order->GetNumberField(TEXT("stepSec"));
	OutInput.AgvCount = static_cast<int32>(Order->GetNumberField(TEXT("agvCount")));
	OutInput.WorkTimePct = Order->GetObjectField(TEXT("variation"))->GetNumberField(TEXT("workTimePct"));
	Order->TryGetStringArrayField(TEXT("cellRules"), OutInput.CellRules);
	FString StartAt;
	Order->TryGetStringField(TEXT("startAt"), StartAt);

	for (const TSharedPtr<FJsonValue>& Value : Order->GetArrayField(TEXT("vehicles")))
	{
		const TSharedPtr<FJsonObject>& Item = Value->AsObject();
		FCELLOSimVehicleOrder& Vehicle = OutInput.Vehicles.AddDefaulted_GetRef();
		Vehicle.VehicleId = Item->GetStringField(TEXT("vehicleId"));
		Item->TryGetStringField(TEXT("orderId"), Vehicle.OrderId);
		Vehicle.Model = Item->GetStringField(TEXT("model"));
		Vehicle.ReleaseSeq = static_cast<int32>(Item->GetNumberField(TEXT("releaseSeq")));
		Vehicle.ReleaseAt = Item->GetNumberField(TEXT("releaseAt"));
		if (const TSharedPtr<FJsonObject>* Std = nullptr; Item->TryGetObjectField(TEXT("stdSec"), Std))
		{
			for (const auto& Pair : (*Std)->Values)
			{
				if (Pair.Value->Type != EJson::Number || Pair.Value->AsNumber() < 0.0)
				{
					OutError = TEXT("Invalid stdSec");
					return false;
				}
				Vehicle.StdSec.Add(CanonicalCellType(FString(Pair.Key)), Pair.Value->AsNumber());
			}
		}
		FString DueAt;
		FDateTime Due, Start;
		if (Item->TryGetStringField(TEXT("dueAt"), DueAt) && FDateTime::ParseIso8601(*DueAt, Due) && FDateTime::ParseIso8601(*StartAt, Start))
		{
			Vehicle.DueSec = (Due - Start).GetTotalSeconds();
		}
		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		if (Item->TryGetArrayField(TEXT("options"), Options))
		{
			for (const TSharedPtr<FJsonValue>& Option : *Options)
			{
				Vehicle.Options.Add(Option->AsString());
			}
		}
	}

	for (const auto& Pair : Order->GetObjectField(TEXT("bufferSize"))->Values)
	{
		OutInput.BufferSize.Add(CanonicalCellType(FString(Pair.Key)), static_cast<int32>(Pair.Value->AsNumber()));
	}

	for (const TSharedPtr<FJsonValue>& Value : Layout->GetArrayField(TEXT("cells")))
	{
		const TSharedPtr<FJsonObject>& Item = Value->AsObject();
		OutInput.Cells.Add({ Item->GetStringField(TEXT("cellId")), CanonicalCellType(Item->GetStringField(TEXT("type"))) });
	}

	for (const auto& Pair : Layout->GetObjectField(TEXT("processFlow"))->Values)
	{
		TArray<FString>& Flow = OutInput.ProcessFlow.Add(FString(Pair.Key));
		for (const TSharedPtr<FJsonValue>& Step : Pair.Value->AsArray())
		{
			Flow.Add(CanonicalCellType(Step->AsString()));
		}
	}

	// 차종 표(models)가 있으면 분 단위 값을 초로 바꿔 쓴다. 없으면 workTimeSec, setupTimeSec(초).
	const TSharedPtr<FJsonObject>* Models = nullptr;
	if (Layout->TryGetObjectField(TEXT("models"), Models))
	{
		for (const auto& Pair : (*Models)->Values)
		{
			const TSharedPtr<FJsonObject> Model = Pair.Value->AsObject();
			FCELLOSimModelDef& Def = OutInput.Models.Add(FString(Pair.Key));
			Def.Powertrain = Model->GetStringField(TEXT("powertrain"));
			for (const auto& Work : Model->GetObjectField(TEXT("workMin"))->Values)
			{
				Def.WorkSec.Add(CanonicalCellType(FString(Work.Key)), Work.Value->AsNumber() * 60.0);
			}
		}
		const TSharedPtr<FJsonObject>* Options = nullptr;
		if (Layout->TryGetObjectField(TEXT("optionAddMin"), Options))
		{
			for (const auto& Option : (*Options)->Values)
			{
				TMap<FString, double>& Add = OutInput.OptionAddSec.Add(FString(Option.Key));
				for (const auto& Process : Option.Value->AsObject()->Values)
				{
					Add.Add(CanonicalCellType(FString(Process.Key)), Process.Value->AsNumber() * 60.0);
				}
			}
		}
		for (const auto& Rule : Layout->GetObjectField(TEXT("setupRules"))->Values)
		{
			const TSharedPtr<FJsonObject> Item = Rule.Value->AsObject();
			FCELLOSimSetupRule& Def = OutInput.SetupRules.Add(CanonicalCellType(FString(Rule.Key)));
			double Minutes = 0.0;
			Def.SamePowertrain = Item->TryGetNumberField(TEXT("samePowertrain"), Minutes) ? Minutes * 60.0 : -1.0;
			Def.OtherPowertrain = Item->TryGetNumberField(TEXT("otherPowertrain"), Minutes) ? Minutes * 60.0 : -1.0;
			Def.ModelChange = Item->TryGetNumberField(TEXT("modelChange"), Minutes) ? Minutes * 60.0 : -1.0;
		}
	}
	else
	{
		ReadNumberMap(*Layout, TEXT("workTimeSec"), OutInput.WorkTimeSec);
		ReadNumberMap(*Layout, TEXT("setupTimeSec"), OutInput.SetupTimeSec);
	}
	OutInput.TravelTimeSec = Layout->GetNumberField(TEXT("travelTimeSec"));

	// layout.json의 "map"에 TestData 아래 폴더 이름을 적으면 그 폴더의 points.csv, edges.csv를 쓴다.
	// 없으면 시나리오 폴더에 points.csv가 있을 때만 쓴다.
	FString MapName;
	FString MapDirectory = Directory;
	if (Layout->TryGetStringField(TEXT("map"), MapName))
	{
		MapDirectory = FPaths::Combine(FPaths::GetPath(Directory), MapName);
	}
	if (IFileManager::Get().FileExists(*FPaths::Combine(MapDirectory, TEXT("points.csv"))))
	{
		OutInput.AgvSpeedCmPerSec = Layout->GetNumberField(TEXT("agvSpeedCmPerSec"));
		if (OutInput.AgvSpeedCmPerSec <= 0.0)
		{
			OutError = TEXT("agvSpeedCmPerSec는 0보다 커야 합니다");
			return false;
		}
		if (!LoadMap(MapDirectory, OutInput, OutError))
		{
			return false;
		}
	}

	if (OutInput.StepSec <= 0.0 || OutInput.AgvCount <= 0 || OutInput.Vehicles.IsEmpty())
	{
		OutError = TEXT("stepSec, agvCount, vehicles 값을 확인하세요");
		return false;
	}
	return true;
}

bool CELLOSimLoader::LoadJson(const FString& Orders, const FString& LayoutText, const FString& RunId, FCELLOSimInput& OutInput, FString& OutError)
{
	TSharedPtr<FJsonObject> Order, Layout;
	FString Id, Map;
	OutError = TEXT("Invalid MES work order or layout");
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Orders), Order)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(LayoutText), Layout)
		|| !Order->TryGetStringField(TEXT("runId"), Id) || Id != RunId
		|| !Order->HasTypedField<EJson::Array>(TEXT("vehicles"))
		|| !Order->HasTypedField<EJson::Object>(TEXT("variation"))
		|| !Order->HasTypedField<EJson::Object>(TEXT("bufferSize"))
		|| !Layout->HasTypedField<EJson::Array>(TEXT("cells"))
		|| !Layout->HasTypedField<EJson::Object>(TEXT("processFlow")))
	{
		return false;
	}
	if (Layout->TryGetStringField(TEXT("map"), Map))
	{
		if (Map.IsEmpty() || Map.Contains(TEXT("..")) || FPaths::GetCleanFilename(Map) != Map || Map.Contains(TEXT(":"))
			|| !IFileManager::Get().FileExists(*FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Map, TEXT("points.csv"))))
		{
			return false;
		}
	}
	for (const auto& Row : Order->GetArrayField(TEXT("vehicles")))
	{
		if (Row->Type != EJson::Object)
		{
			return false;
		}
		const auto& Item = Row->AsObject();
		if (Item->HasField(TEXT("stdSec")) && !Item->HasTypedField<EJson::Object>(TEXT("stdSec")))
		{
			return false;
		}
	}
	if (!ParseInput(Order, Layout, FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData/MES")), OutInput, OutError))
	{
		return false;
	}
	TSet<FString> Ids;
	for (const auto& Vehicle : OutInput.Vehicles)
	{
		const auto* Flow = OutInput.ProcessFlow.Find(Vehicle.Model);
		if (!Flow || Flow->IsEmpty() || Vehicle.VehicleId.IsEmpty() || Ids.Contains(Vehicle.VehicleId)
			|| (!OutInput.Models.IsEmpty() && !OutInput.Models.Contains(Vehicle.Model)))
		{
			return false;
		}
		Ids.Add(Vehicle.VehicleId);
		for (const auto& Type : *Flow)
		{
			if (!OutInput.Cells.ContainsByPredicate([&](const auto& Cell) { return Cell.Type == Type; }))
			{
				return false;
			}
		}
	}
	OutError.Reset();
	return true;
}

bool CELLOSimLoader::LoadFromDirectory(const FString& Directory, FCELLOSimInput& OutInput, FString& OutError)
{
	const TSharedPtr<FJsonObject> Order = ReadJson(FPaths::Combine(Directory, TEXT("workorder.json")), OutError);
	const TSharedPtr<FJsonObject> Layout = ReadJson(FPaths::Combine(Directory, TEXT("layout.json")), OutError);
	if (!Order || !Layout)
	{
		return false;
	}

	return ParseInput(Order, Layout, Directory, OutInput, OutError);
}


bool CELLOSimLoader::ParseStrategy(const FString& Json, FCELLOSimStrategySpec& OutSpec, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("전략 지시서 JSON을 읽지 못했습니다");
		return false;
	}
	OutSpec = FCELLOSimStrategySpec();
	if (!Root->TryGetStringField(TEXT("strategyId"), OutSpec.StrategyId) || !Root->TryGetStringField(TEXT("ruleSetVersion"), OutSpec.RuleSetVersion))
	{
		OutError = TEXT("전략 지시서에 strategyId, ruleSetVersion이 필요합니다");
		return false;
	}
	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (Root->TryGetObjectField(TEXT("params"), Params))
	{
		for (const auto& Pair : (*Params)->Values)
		{
			if (Pair.Value->Type != EJson::Number)
			{
				OutError = FString::Printf(TEXT("파라미터 %s는 숫자여야 합니다"), *Pair.Key);
				return false;
			}
			OutSpec.Params.Add(FString(Pair.Key), Pair.Value->AsNumber());
		}
	}
	Root->TryGetStringArrayField(TEXT("requiredOrderIds"), OutSpec.RequiredOrderIds);
	return CELLOSimStrategy::Validate(OutSpec, OutError);
}

bool CELLOSimLoader::SetStrategy(FCELLOSimInput& Input, const FString& Json, FString& OutError)
{
	FCELLOSimStrategySpec Spec;
	if (!ParseStrategy(Json, Spec, OutError))
	{
		return false;
	}
	Input.Strategy = Spec;
	Input.bHasStrategy = true;
	return true;
}

bool CELLOSimLoader::SetDisruptionResponse(FCELLOSimInput& Input, const FString& Response, FString& OutError)
{
	if (Response != TEXT("RULE") && Response != TEXT("LIMITED"))
	{
		OutError = FString::Printf(TEXT("돌발상황 대응 방식은 RULE 또는 LIMITED여야 합니다: %s"), *Response);
		return false;
	}
	Input.bAvoidDownCells = Response == TEXT("RULE");
	return true;
}

bool CELLOSimLoader::SetDisruption(FCELLOSimInput& Input, const FString& Json, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	FString ScenarioId;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()
		|| !Root->TryGetStringField(TEXT("scenarioId"), ScenarioId) || !Root->TryGetArrayField(TEXT("events"), Items))
	{
		OutError = TEXT("돌발상황 시나리오에 scenarioId와 events가 필요합니다");
		return false;
	}
	FString Response = TEXT("RULE");
	Root->TryGetStringField(TEXT("response"), Response);
	if (!SetDisruptionResponse(Input, Response, OutError))
	{
		return false;
	}

	TArray<FCELLOSimCellStatusChange> Changes;
	for (const TSharedPtr<FJsonValue>& Value : *Items)
	{
		const TSharedPtr<FJsonObject> Item = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
		FString EventType, ResourceType, Status;
		FCELLOSimCellStatusChange Change;
		Change.ScenarioId = ScenarioId;
		Change.Source = TEXT("SIMULATION");
		if (!Item.IsValid() || !Item->TryGetStringField(TEXT("eventType"), EventType) || EventType != TEXT("CELL_STATUS_CHANGED")
			|| !Item->TryGetStringField(TEXT("resourceType"), ResourceType) || ResourceType != TEXT("CELL"))
		{
			OutError = ScenarioId + TEXT(": 지금은 셀(CELL)의 CELL_STATUS_CHANGED 사건만 받습니다");
			return false;
		}
		if (!Item->TryGetStringField(TEXT("resourceId"), Change.CellId)
			|| !Input.Cells.ContainsByPredicate([&Change](const FCELLOSimCellDef& Cell) { return Cell.CellId == Change.CellId; }))
		{
			OutError = FString::Printf(TEXT("%s: 모르는 셀 %s"), *ScenarioId, *Change.CellId);
			return false;
		}
		if (!Item->TryGetStringField(TEXT("status"), Status) || (Status != TEXT("UNAVAILABLE") && Status != TEXT("AVAILABLE")))
		{
			OutError = FString::Printf(TEXT("%s: 셀 상태는 UNAVAILABLE 또는 AVAILABLE이어야 합니다"), *ScenarioId);
			return false;
		}
		Change.bAvailable = Status == TEXT("AVAILABLE");
		if (!Item->TryGetNumberField(TEXT("simulationTime"), Change.Time) || Change.Time < 0.0)
		{
			OutError = FString::Printf(TEXT("%s: simulationTime(시작부터 초)이 필요합니다"), *ScenarioId);
			return false;
		}
		if (Item->TryGetNumberField(TEXT("duration"), Change.DurationSec) && (Change.DurationSec <= 0.0 || Change.bAvailable))
		{
			OutError = FString::Printf(TEXT("%s: duration은 UNAVAILABLE에만 쓰고 0보다 커야 합니다"), *ScenarioId);
			return false;
		}
		Item->TryGetStringField(TEXT("source"), Change.Source);
		Changes.Add(Change);
	}

	// 같은 셀의 고장이 겹치면 어느 복구가 맞는지 알 수 없어 거부한다.
	Changes.StableSort([](const FCELLOSimCellStatusChange& A, const FCELLOSimCellStatusChange& B) { return A.Time < B.Time; });
	TMap<FString, double> DownUntil;
	for (const FCELLOSimCellStatusChange& Change : Changes)
	{
		const double* Until = DownUntil.Find(Change.CellId);
		const bool bDown = Until && *Until > Change.Time;
		if (bDown != Change.bAvailable)
		{
			OutError = FString::Printf(TEXT("%s: %s의 고장·복구 순서가 맞지 않습니다(%.0f초)"), *ScenarioId, *Change.CellId, Change.Time);
			return false;
		}
		DownUntil.Add(Change.CellId, Change.bAvailable ? Change.Time : Change.DurationSec > 0.0 ? Change.Time + Change.DurationSec : TNumericLimits<double>::Max());
	}
	Input.CellStatusChanges = Changes;
	return true;
}

bool CELLOSimLoader::ApplyOverrides(FCELLOSimInput& Input, int32 AgvCount, int32 BufferSize, const FString& MapDirectory, double AgvSpeedCmPerSec, FString& OutError)
{
	if (AgvCount > 0)
	{
		Input.AgvCount = AgvCount;
	}
	if (BufferSize >= 0)
	{
		for (TPair<FString, int32>& Pair : Input.BufferSize)
		{
			Pair.Value = BufferSize;
		}
	}
	if (!MapDirectory.IsEmpty())
	{
		Input.Points.Empty();
		Input.Edges.Empty();
		Input.AgvSpeedCmPerSec = AgvSpeedCmPerSec > 0.0 ? AgvSpeedCmPerSec : 40.0;
		return LoadMap(MapDirectory, Input, OutError);
	}
	return true;
}

bool CELLOSimLoader::ParseSeconds(const FString& Text, double& OutSeconds)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	if (!Trimmed.IsNumeric())
	{
		return false;
	}
	const double Value = FCString::Atod(*Trimmed);
	if (!FMath::IsFinite(Value) || Value < 0.0)
	{
		return false;
	}
	OutSeconds = Value;
	return true;
}

bool CELLOSimLoader::ParseWorkDelay(const FString& Text, FString& OutCellId, double& OutAt, double& OutExtraSec)
{
	FString CellId, Rest, At, Extra;
	if (!Text.Split(TEXT("@"), &CellId, &Rest) || !Rest.Split(TEXT("+"), &At, &Extra))
	{
		return false;
	}
	OutCellId = CellId.TrimStartAndEnd();
	return !OutCellId.IsEmpty() && ParseSeconds(At, OutAt) && ParseSeconds(Extra, OutExtraSec) && OutExtraSec > 0.0;
}
