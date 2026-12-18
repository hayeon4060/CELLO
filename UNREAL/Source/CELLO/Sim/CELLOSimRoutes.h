// 길 표에서 방향을 지키는 최단 경로를 구한다. 규칙은 docs/07 §5 참고.
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

class FCELLOSimRoutes
{
public:
	/** 길 표를 읽는다. 길이 지점에 없거나 거리가 직선거리보다 짧으면 false. */
	bool Build(const TArray<FCELLOSimPoint>& Points, const TArray<FCELLOSimEdge>& Edges, FString& OutError);

	/** From에서 To까지의 최단 경로. 갈 수 없으면 false. 같은 거리면 지점 id가 작은 쪽을 고른다. */
	bool Find(const FString& From, const FString& To, double& OutDistance, TArray<FString>* OutPath = nullptr) const;
	/** 경로의 각 지점까지 누적한 간선 거리(cm). */
	TArray<double> PathOffsets(const TArray<FString>& Path) const;

	bool HasPoint(const FString& Id) const { return Index.Contains(Id); }

private:
	struct FResult
	{
		TArray<double> Distance;
		TArray<int32> Previous;
	};

	const FResult& From(int32 Source) const;

	TArray<FString> Ids;
	TMap<FString, int32> Index;
	TArray<TArray<TPair<int32, double>>> Out;
	mutable TMap<int32, FResult> Cache;
};
