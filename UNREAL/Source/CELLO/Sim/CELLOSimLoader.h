// workorder.json + layout.json 읽기 (docs/06 §4, layout은 테스트용 임시 형식)
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

namespace CELLOSimLoader
{
	bool LoadJson(const FString& Orders, const FString& LayoutText, const FString& RunId, FCELLOSimInput& OutInput, FString& OutError);
	bool LoadFromDirectory(const FString& Directory, FCELLOSimInput& OutInput, FString& OutError);
}
