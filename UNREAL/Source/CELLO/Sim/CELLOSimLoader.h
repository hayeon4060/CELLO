// workorder.json + layout.json 읽기 (docs/06 §4, layout은 테스트용 임시 형식)
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

namespace CELLOSimLoader
{
	bool LoadFromDirectory(const FString& Directory, FCELLOSimInput& OutInput, FString& OutError);
}
