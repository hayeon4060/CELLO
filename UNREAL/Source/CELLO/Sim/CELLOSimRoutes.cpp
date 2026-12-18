#include "CELLOSimRoutes.h"

bool FCELLOSimRoutes::Build(const TArray<FCELLOSimPoint>& Points, const TArray<FCELLOSimEdge>& Edges, FString& OutError)
{
	Ids.Reset();
	Index.Reset();
	Out.Reset();
	Cache.Reset();

	// 지점 id 순으로 번호를 매겨 같은 거리일 때의 선택을 고정한다.
	TArray<const FCELLOSimPoint*> Sorted;
	for (const FCELLOSimPoint& Point : Points)
	{
		Sorted.Add(&Point);
	}
	Sorted.Sort([](const FCELLOSimPoint& A, const FCELLOSimPoint& B) { return A.Id < B.Id; });
	for (const FCELLOSimPoint* Point : Sorted)
	{
		if (Index.Contains(Point->Id))
		{
			OutError = FString::Printf(TEXT("지점 id가 겹칩니다: %s"), *Point->Id);
			return false;
		}
		Index.Add(Point->Id, Ids.Num());
		Ids.Add(Point->Id);
	}
	Out.SetNum(Ids.Num());

	TMap<FString, const FCELLOSimPoint*> ById;
	for (const FCELLOSimPoint& Point : Points)
	{
		ById.Add(Point.Id, &Point);
	}
	for (const FCELLOSimEdge& Edge : Edges)
	{
		const int32* From = Index.Find(Edge.From);
		const int32* To = Index.Find(Edge.To);
		if (!From || !To)
		{
			OutError = FString::Printf(TEXT("길 표에 없는 지점입니다: %s -> %s"), *Edge.From, *Edge.To);
			return false;
		}
		const FCELLOSimPoint& A = *ById.FindChecked(Edge.From);
		const FCELLOSimPoint& B = *ById.FindChecked(Edge.To);
		const double Straight = FMath::Sqrt(FMath::Square(A.X - B.X) + FMath::Square(A.Y - B.Y));
		if (Edge.Distance <= 0.0 || Edge.Distance < Straight - 1.0)
		{
			OutError = FString::Printf(TEXT("길 거리가 직선거리보다 짧습니다: %s -> %s (%.0f < %.0f)"), *Edge.From, *Edge.To, Edge.Distance, Straight);
			return false;
		}
		Out[*From].Add(TPair<int32, double>(*To, Edge.Distance));
	}
	return true;
}

const FCELLOSimRoutes::FResult& FCELLOSimRoutes::From(int32 Source) const
{
	if (const FResult* Found = Cache.Find(Source))
	{
		return *Found;
	}

	FResult& Result = Cache.Add(Source);
	Result.Distance.Init(TNumericLimits<double>::Max(), Ids.Num());
	Result.Previous.Init(INDEX_NONE, Ids.Num());
	TArray<bool> Done;
	Done.Init(false, Ids.Num());
	Result.Distance[Source] = 0.0;

	while (true)
	{
		// 번호(= id 순)가 작은 쪽을 먼저 고른다.
		int32 Best = INDEX_NONE;
		for (int32 Node = 0; Node < Ids.Num(); ++Node)
		{
			if (!Done[Node] && Result.Distance[Node] < TNumericLimits<double>::Max()
				&& (Best == INDEX_NONE || Result.Distance[Node] < Result.Distance[Best]))
			{
				Best = Node;
			}
		}
		if (Best == INDEX_NONE)
		{
			break;
		}
		Done[Best] = true;
		for (const TPair<int32, double>& Edge : Out[Best])
		{
			const double Candidate = Result.Distance[Best] + Edge.Value;
			const double Current = Result.Distance[Edge.Key];
			if (Candidate < Current - KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Candidate, Current) && Result.Previous[Edge.Key] != INDEX_NONE && Best < Result.Previous[Edge.Key]))
			{
				Result.Distance[Edge.Key] = Candidate;
				Result.Previous[Edge.Key] = Best;
			}
		}
	}
	return Result;
}

bool FCELLOSimRoutes::Find(const FString& FromId, const FString& ToId, double& OutDistance, TArray<FString>* OutPath) const
{
	const int32* Source = Index.Find(FromId);
	const int32* Target = Index.Find(ToId);
	if (!Source || !Target)
	{
		return false;
	}
	const FResult& Result = From(*Source);
	if (Result.Distance[*Target] == TNumericLimits<double>::Max())
	{
		return false;
	}
	OutDistance = Result.Distance[*Target];
	if (OutPath)
	{
		OutPath->Reset();
		for (int32 Node = *Target; Node != INDEX_NONE; Node = Result.Previous[Node])
		{
			OutPath->Insert(Ids[Node], 0);
		}
	}
	return true;
}

TArray<double> FCELLOSimRoutes::PathOffsets(const TArray<FString>& Path) const
{
	TArray<double> Offsets;
	if (Path.IsEmpty())
	{
		return Offsets;
	}
	Offsets.Add(0.0);
	for (int32 I = 1; I < Path.Num(); ++I)
	{
		const int32 From = Index.FindChecked(Path[I - 1]);
		const int32 To = Index.FindChecked(Path[I]);
		double Distance = TNumericLimits<double>::Max();
		for (const auto& Edge : Out[From])
		{
			if (Edge.Key == To)
			{
				Distance = FMath::Min(Distance, Edge.Value);
			}
		}
		check(Distance < TNumericLimits<double>::Max());
		Offsets.Add(Offsets.Last() + Distance);
	}
	return Offsets;
}
