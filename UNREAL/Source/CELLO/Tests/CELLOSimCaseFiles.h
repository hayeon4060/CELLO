// 정합 시험 사례 파일(MES/backend/plan/testvectors)을 모두 읽어 하나로 합친다.
//  strategy_cases.json       v0.3 사례 51개
//  strategy_cases_v0.4.json  v0.4 사례 58개(있을 때만)
//  strategy_cases_v0.5.json  v0.5 사례 38개(있을 때만)
// Java 사건 파일은 사례마다 Saved/Sim/plan_<tag>.json 이다(ExportPlans로 만든다. 규칙 버전마다 그 버전을 지원하는 Java로).
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace CELLOSimCaseFiles
{
	/** conditions는 첫 파일 것, cases는 모든 파일의 사례를 이어 붙인다. 첫 파일이 없으면 null. */
	inline TSharedPtr<FJsonObject> LoadAll(bool bIncludeV04 = true)
	{
		TSharedPtr<FJsonObject> Merged;
		TArray<TSharedPtr<FJsonValue>> Cases;
		for (const TCHAR* Name : { TEXT("strategy_cases.json"), TEXT("strategy_cases_v0.4.json"), TEXT("strategy_cases_v0.5.json") })
		{
			if (!bIncludeV04 && FString(Name).Contains(TEXT("v0.4")))
			{
				continue;
			}
			FString Text;
			TSharedPtr<FJsonObject> Doc;
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../MES/backend/plan/testvectors"), Name));
			if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc.IsValid())
			{
				continue;
			}
			if (!Merged.IsValid())
			{
				Merged = Doc;
			}
			Cases.Append(Doc->GetArrayField(TEXT("cases")));
		}
		if (Merged.IsValid())
		{
			Merged->SetArrayField(TEXT("cases"), Cases);
		}
		return Merged;
	}
}
