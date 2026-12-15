// 같은 시계로 여러 공장(비교안)을 함께 돌린다. 안마다 코어 1개. 하연 님 비교 화면의 2~4개 안.
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimCore.h"

class FCELLOSimMulti
{
public:
	/** 공장을 하나 더한다. 모든 공장의 StepSec이 같아야 한다. 안 이름과 함께 순번을 돌려준다. 실패하면 INDEX_NONE. */
	int32 AddFactory(const FString& Name, const FCELLOSimInput& Input, FString& OutError);

	/** 끝나지 않은 모든 공장을 한 스텝씩 진행한다. 시계는 하나다. */
	void Step();

	/** 모든 공장이 끝날 때까지 진행한다. */
	bool RunToEnd(double MaxTime = 7.0 * 24.0 * 3600.0);

	bool IsFinished() const;
	double GetTime() const { return Now; }
	int32 Num() const { return Factories.Num(); }
	const FString& GetName(int32 Index) const { return Names[Index]; }
	const FCELLOSimCore& Get(int32 Index) const { return *Factories[Index]; }

private:
	TArray<TUniquePtr<FCELLOSimCore>> Factories;
	TArray<FString> Names;
	double StepSec = 0.0;
	double Now = 0.0;
};
