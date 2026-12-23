#include "CELLOSimBottleneckPlan.h"

// 유니티 빌드에서 다른 파일의 이름과 섞이지 않게 이름 있는 namespace에 둔다.
namespace CELLOSimBottleneckPlanDetail
{
	using FJob = FCELLOSimBottleneckPlan::FJob;

	constexpr double Infinite = TNumericLimits<double>::Max() / 4.0;
	/** 상태(차종별 셀 배정) 하나에서 보는 대수 나눔의 최대 개수. Java와 같다. */
	constexpr int32 MaxSplitsPerState = 2000;

	/** 차종 하나를 어느 셀이 맡는가 */
	enum : int32 { FirstCell = 0, SecondCell = 1, BothCells = 2 };

	struct FGroup
	{
		TArray<FJob> Jobs;
		double MinHead = 0.0;
		double MinTail = 0.0;
		double Work = 0.0;
	};

	/** 하한 근처의 나눔 하나. Split은 둘 다 맡는 차종마다 첫 셀이 받는 대수다. */
	struct FDivision
	{
		double Value = 0.0;
		int32 State = 0;
		int32 Order = 0;
		TArray<int32> Split;
	};

	/** 덩어리 순서를 비교하는 값. 앞에서부터 사전식으로 비교한다. */
	struct FLabel
	{
		double Tardiness = 0.0;
		double Finish = 0.0;
		double End = 0.0;
		double Setup = 0.0;
		int32 Previous = INDEX_NONE;
		bool bSet = false;

		bool operator<(const FLabel& Other) const
		{
			if (Tardiness != Other.Tardiness) return Tardiness < Other.Tardiness;
			if (Finish != Other.Finish) return Finish < Other.Finish;
			if (End != Other.End) return End < Other.End;
			return Setup < Other.Setup;
		}
	};

	int64 GreatestCommonDivisor(int64 A, int64 B)
	{
		while (B != 0)
		{
			const int64 Rest = A % B;
			A = B;
			B = Rest;
		}
		return FMath::Abs(A);
	}

	/** 첫 차종이 가장 높은 자리인 3진수 */
	void Decode(int32 State, TArray<int32>& Out)
	{
		for (int32 I = Out.Num() - 1; I >= 0; --I)
		{
			Out[I] = State % 3;
			State /= 3;
		}
	}

	TArray<bool> Shift(const TArray<bool>& Reach, int32 By)
	{
		TArray<bool> Out;
		Out.Init(false, Reach.Num());
		for (int32 W = 0; W + By < Reach.Num(); ++W)
		{
			Out[W + By] = Reach[W];
		}
		return Out;
	}

	/** Reach의 값마다 Sums 중 하나를 더해 만들 수 있는 값 */
	TArray<bool> AddAnyOf(const TArray<bool>& Reach, const TArray<int32>& Sums)
	{
		TArray<bool> Out;
		Out.Init(false, Reach.Num());
		for (const int32 Sum : Sums)
		{
			for (int32 W = 0; W + Sum < Reach.Num(); ++W)
			{
				Out[W + Sum] |= Reach[W];
			}
		}
		return Out;
	}

	/** 다른 차종을 거쳐 가는 경우까지 본 최소 셋업 */
	TArray<TArray<double>> ShortestSetup(TArray<TArray<double>> Setup)
	{
		const int32 N = Setup.Num();
		for (int32 K = 0; K < N; ++K)
		{
			for (int32 I = 0; I < N; ++I)
			{
				for (int32 J = 0; J < N; ++J)
				{
					Setup[I][J] = FMath::Min(Setup[I][J], Setup[I][K] + Setup[K][J]);
				}
			}
		}
		return Setup;
	}

	/** 차종 집합 Mask를 한 셀이 맡을 때 작업 말고 드는 최소 시간: 첫 차종 head + 최소 셋업 경로 + 끝 차종 tail */
	double FixedTime(int32 Mask, const TArray<TArray<double>>& Setup, const TArray<FGroup>& Groups)
	{
		TArray<int32> Models;
		for (int32 I = 0; I < Groups.Num(); ++I)
		{
			if (Mask & (1 << I))
			{
				Models.Add(I);
			}
		}
		const int32 N = Models.Num();
		if (N == 1)
		{
			return Groups[Models[0]].MinHead + Groups[Models[0]].MinTail;
		}

		const int32 Full = (1 << N) - 1;
		double Best = Infinite;
		TArray<double> Path;
		for (int32 First = 0; First < N; ++First)
		{
			// Path[Set * N + Last]: First에서 시작해 Set을 모두 거쳐 Last로 끝나는 최소 셋업
			Path.Init(Infinite, (Full + 1) * N);
			Path[(1 << First) * N + First] = 0.0;
			for (int32 Set = 0; Set <= Full; ++Set)
			{
				if (!(Set & (1 << First)))
				{
					continue;
				}
				for (int32 I = 0; I < N; ++I)
				{
					const double Current = Path[Set * N + I];
					if (Current >= Infinite)
					{
						continue;
					}
					for (int32 J = 0; J < N; ++J)
					{
						if (!(Set & (1 << J)))
						{
							double& Next = Path[(Set | (1 << J)) * N + J];
							Next = FMath::Min(Next, Current + Setup[Models[I]][Models[J]]);
						}
					}
				}
			}

			const FGroup& FirstGroup = Groups[Models[First]];
			double Cycle = Infinite;
			for (int32 Last = 0; Last < N; ++Last)
			{
				const double Length = Path[Full * N + Last];
				if (Last == First)
				{
					continue;
				}
				if (Length < Infinite)
				{
					Best = FMath::Min(Best, FirstGroup.MinHead + Length + Groups[Models[Last]].MinTail);
				}
				Cycle = FMath::Min(Cycle, Length + Setup[Models[Last]][Models[First]]);
			}
			// 2대 이상이면 같은 차종으로 시작해서 끝낼 수도 있다.
			if (FirstGroup.Jobs.Num() >= 2)
			{
				Best = FMath::Min(Best, FirstGroup.MinHead + Cycle + FirstGroup.MinTail);
			}
		}
		return Best;
	}

	void AppendBlock(FLabel& Label, TConstArrayView<FJob> Block, double MarginSec)
	{
		for (const FJob& Job : Block)
		{
			Label.End = FMath::Max(Label.End, Job.Head) + Job.Work;
			Label.Tardiness += FMath::Max(0.0, Label.End + Job.Tail + MarginSec - Job.Due);
			Label.Finish = FMath::Max(Label.Finish, Label.End + Job.Tail);
		}
	}

	/** 셀 하나의 덩어리 순서. 부분집합마다 가장 좋은 라벨 하나만 남긴다. */
	TArray<int32> OrderBlocks(const TArray<int32>& Models, const TArray<TConstArrayView<FJob>>& Blocks,
		const TArray<TArray<double>>& Setup, double MarginSec, FLabel& OutBest)
	{
		const int32 N = Blocks.Num();
		const int32 Full = (1 << N) - 1;
		TArray<FLabel> Labels;
		Labels.SetNum((Full + 1) * N);
		for (int32 I = 0; I < N; ++I)
		{
			FLabel& Label = Labels[(1 << I) * N + I];
			Label.bSet = true;
			Label.End = Blocks[I][0].Head;
			for (const FJob& Job : Blocks[I])
			{
				Label.End = FMath::Min(Label.End, Job.Head);
			}
			AppendBlock(Label, Blocks[I], MarginSec);
		}
		for (int32 Set = 1; Set <= Full; ++Set)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const FLabel From = Labels[Set * N + I];
				if (!From.bSet)
				{
					continue;
				}
				for (int32 J = 0; J < N; ++J)
				{
					if (Set & (1 << J))
					{
						continue;
					}
					FLabel Next = From;
					const double Change = Setup[Models[I]][Models[J]];
					Next.End += Change;
					Next.Setup += Change;
					Next.Previous = I;
					AppendBlock(Next, Blocks[J], MarginSec);
					FLabel& Current = Labels[(Set | (1 << J)) * N + J];
					if (!Current.bSet || Next < Current)
					{
						Current = Next;
					}
				}
			}
		}

		int32 Last = INDEX_NONE;
		for (int32 I = 0; I < N; ++I)
		{
			const FLabel& Label = Labels[Full * N + I];
			if (Label.bSet && (Last == INDEX_NONE || Label < Labels[Full * N + Last]))
			{
				Last = I;
			}
		}
		OutBest = Labels[Full * N + Last];

		TArray<int32> Order;
		for (int32 Set = Full; Last != INDEX_NONE;)
		{
			Order.Insert(Last, 0);
			const int32 Previous = Labels[Set * N + Last].Previous;
			Set &= ~(1 << Last);
			Last = Previous;
		}
		return Order;
	}
}

TSharedPtr<FCELLOSimBottleneckPlan> FCELLOSimBottleneckPlan::MakeOnce(FMemo& Memo, const TArray<FJob>& Jobs, const TArray<TArray<double>>& Setup,
	const TArray<int32>& BottleneckCells, int32 VehicleCount, double MarginSec, double Slack, int32 Top)
{
	if (!Memo.bValid || Memo.Jobs != Jobs || Memo.Setup != Setup || Memo.BottleneckCells != BottleneckCells || Memo.VehicleCount != VehicleCount
		|| Memo.MarginSec != MarginSec || Memo.Slack != Slack || Memo.Top != Top)
	{
		Memo = { true, Jobs, Setup, BottleneckCells, VehicleCount, MarginSec, Slack, Top,
			Make(Jobs, Setup, BottleneckCells, VehicleCount, MarginSec, Slack, Top) };
	}
	return Memo.Plan;
}

TSharedPtr<FCELLOSimBottleneckPlan> FCELLOSimBottleneckPlan::Make(const TArray<FJob>& Jobs, const TArray<TArray<double>>& Setup,
	const TArray<int32>& BottleneckCells, int32 VehicleCount, double MarginSec, double Slack, int32 Top)
{
	using namespace CELLOSimBottleneckPlanDetail;

	if (BottleneckCells.Num() != 2 || Jobs.IsEmpty())
	{
		return nullptr;
	}

	// 차종별 묶음(차종 번호 순). 묶음 안은 납기, 차량 번호 순.
	TArray<FGroup> Groups;
	TArray<int32> GroupModel;
	for (int32 Model = 0; Model < Setup.Num(); ++Model)
	{
		FGroup Group;
		for (const FJob& Job : Jobs)
		{
			if (Job.Model == Model)
			{
				Group.Jobs.Add(Job);
			}
		}
		if (Group.Jobs.IsEmpty())
		{
			continue;
		}
		Group.Jobs.Sort([](const FJob& A, const FJob& B) { return A.Due != B.Due ? A.Due < B.Due : A.Vehicle < B.Vehicle; });
		Group.MinHead = Group.Jobs[0].Head;
		Group.MinTail = Group.Jobs[0].Tail;
		for (const FJob& Job : Group.Jobs)
		{
			Group.MinHead = FMath::Min(Group.MinHead, Job.Head);
			Group.MinTail = FMath::Min(Group.MinTail, Job.Tail);
			Group.Work += Job.Work;
		}
		Groups.Add(MoveTemp(Group));
		GroupModel.Add(Model);
	}
	const int32 GroupCount = Groups.Num();
	if (GroupCount > 12)
	{
		return nullptr;
	}
	TArray<TArray<double>> GroupSetup;
	for (int32 A = 0; A < GroupCount; ++A)
	{
		TArray<double>& Row = GroupSetup.AddDefaulted_GetRef();
		for (int32 B = 0; B < GroupCount; ++B)
		{
			Row.Add(Setup[GroupModel[A]][GroupModel[B]]);
		}
	}
	const TArray<TArray<double>> MinSetup = ShortestSetup(GroupSetup);

	// 첫 셀 작업 합으로 가능한 값을 작업시간의 최대공약수 단위로 센다.
	double TotalWork = 0.0;
	int64 Unit = 0;
	for (const FGroup& Group : Groups)
	{
		TotalWork += Group.Work;
		for (const FJob& Job : Group.Jobs)
		{
			Unit = GreatestCommonDivisor(Unit, FMath::RoundToInt64(Job.Work));
		}
	}
	Unit = FMath::Max<int64>(Unit, 1);
	auto ToUnits = [Unit](double Seconds) { return static_cast<int32>(FMath::RoundToInt64(Seconds) / Unit); };
	const int32 TotalUnits = ToUnits(TotalWork);
	// 차종마다 일부 차량의 작업 합으로 만들 수 있는 값
	TArray<TArray<int32>> PartialSums;
	for (const FGroup& Group : Groups)
	{
		TArray<bool> Reach;
		Reach.Init(false, TotalUnits + 1);
		Reach[0] = true;
		for (const FJob& Job : Group.Jobs)
		{
			const int32 Units = ToUnits(Job.Work);
			for (int32 W = TotalUnits - Units; W >= 0; --W)
			{
				if (Reach[W])
				{
					Reach[W + Units] = true;
				}
			}
		}
		TArray<int32>& Sums = PartialSums.AddDefaulted_GetRef();
		for (int32 W = 0; W <= TotalUnits; ++W)
		{
			if (Reach[W])
			{
				Sums.Add(W);
			}
		}
	}

	// 1) 분할 하한
	int32 StateCount = 1;
	for (int32 I = 0; I < GroupCount; ++I)
	{
		StateCount *= 3;
	}
	TArray<double> FixedCache;
	FixedCache.Init(-1.0, 1 << GroupCount);
	auto Fixed = [&](int32 Mask)
	{
		if (FixedCache[Mask] < 0.0)
		{
			FixedCache[Mask] = FixedTime(Mask, MinSetup, Groups);
		}
		return FixedCache[Mask];
	};
	TArray<double> FixedFirst, FixedSecond;
	FixedFirst.Init(Infinite, StateCount);
	FixedSecond.Init(Infinite, StateCount);
	TArray<int32> Assigned;
	Assigned.Init(FirstCell, GroupCount);
	double LowerBound = Infinite;
	for (int32 State = 0; State < StateCount; ++State)
	{
		Decode(State, Assigned);
		int32 FirstMask = 0, SecondMask = 0;
		bool bPossible = true;
		for (int32 I = 0; I < GroupCount; ++I)
		{
			bPossible &= Assigned[I] != BothCells || Groups[I].Jobs.Num() >= 2;
			FirstMask |= Assigned[I] != SecondCell ? 1 << I : 0;
			SecondMask |= Assigned[I] != FirstCell ? 1 << I : 0;
		}
		if (!bPossible || FirstMask == 0 || SecondMask == 0)
		{
			continue;
		}
		const double F1 = FixedFirst[State] = Fixed(FirstMask);
		const double F2 = FixedSecond[State] = Fixed(SecondMask);
		if (FMath::Max(F1, F2) >= LowerBound)
		{
			continue;
		}
		TArray<bool> Reach;
		Reach.Init(false, TotalUnits + 1);
		Reach[0] = true;
		for (int32 I = 0; I < GroupCount; ++I)
		{
			if (Assigned[I] == FirstCell)
			{
				Reach = Shift(Reach, ToUnits(Groups[I].Work));
			}
			else if (Assigned[I] == BothCells)
			{
				Reach = AddAnyOf(Reach, PartialSums[I]);
			}
		}
		for (int32 W = 0; W <= TotalUnits; ++W)
		{
			if (Reach[W])
			{
				const double FirstWork = static_cast<double>(W * Unit);
				LowerBound = FMath::Min(LowerBound, FMath::Max(F1 + FirstWork, F2 + TotalWork - FirstWork));
			}
		}
	}
	if (LowerBound >= Infinite)
	{
		return nullptr;
	}

	// 2) 하한 근처의 나눔(값 -> 상태 -> 나열 순서)
	const double Limit = LowerBound * (1.0 + Slack);
	TArray<FDivision> Divisions;
	for (int32 State = 0; State < StateCount; ++State)
	{
		if (FixedFirst[State] >= Infinite || FMath::Max(FixedFirst[State], FixedSecond[State]) + TotalWork / 2.0 > Limit)
		{
			continue;
		}
		Decode(State, Assigned);
		TArray<int32> Split;
		Split.Init(0, GroupCount);
		for (int32 I = 0; I < GroupCount; ++I)
		{
			Split[I] = Assigned[I] == BothCells ? 1 : 0;
		}
		// 나뉘는 차종마다 1..(대수 - 1). 앞 차종이 가장 느리게 바뀐다.
		for (int32 Tried = 0; Tried < MaxSplitsPerState; ++Tried)
		{
			double FirstWork = 0.0;
			for (int32 I = 0; I < GroupCount; ++I)
			{
				if (Assigned[I] == FirstCell)
				{
					FirstWork += Groups[I].Work;
				}
				for (int32 Q = 0; Q < Split[I]; ++Q)
				{
					FirstWork += Groups[I].Jobs[Q].Work;
				}
			}
			const double Value = FMath::Max(FixedFirst[State] + FirstWork, FixedSecond[State] + TotalWork - FirstWork);
			if (Value <= Limit)
			{
				Divisions.Add({ Value, State, Divisions.Num(), Split });
			}

			int32 Digit = GroupCount - 1;
			for (; Digit >= 0; --Digit)
			{
				if (Assigned[Digit] != BothCells)
				{
					continue;
				}
				if (++Split[Digit] < Groups[Digit].Jobs.Num())
				{
					break;
				}
				Split[Digit] = 1;
			}
			if (Digit < 0)
			{
				break;
			}
		}
	}
	Divisions.Sort([](const FDivision& A, const FDivision& B)
	{
		if (A.Value != B.Value) return A.Value < B.Value;
		return A.State != B.State ? A.State < B.State : A.Order < B.Order;
	});

	// 나눔 선택: 예상 지연 합 -> 예상 완료 -> 분할 하한 값
	bool bFound = false;
	double BestTardiness = 0.0, BestFinish = 0.0, BestValue = 0.0;
	TArray<FJob> BestSequence[2];
	for (int32 Index = 0; Index < FMath::Min(Top, Divisions.Num()); ++Index)
	{
		const FDivision& Division = Divisions[Index];
		Decode(Division.State, Assigned);
		double Tardiness = 0.0, Finish = 0.0;
		TArray<FJob> Sequence[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			TArray<int32> Models;
			TArray<TConstArrayView<FJob>> Blocks;
			for (int32 I = 0; I < GroupCount; ++I)
			{
				const TConstArrayView<FJob> All(Groups[I].Jobs);
				if (Assigned[I] == BothCells)
				{
					Blocks.Add(Side == 0 ? All.Left(Division.Split[I]) : All.RightChop(Division.Split[I]));
				}
				else if (Assigned[I] == Side)
				{
					Blocks.Add(All);
				}
				else
				{
					continue;
				}
				Models.Add(I);
			}
			FLabel Label;
			for (const int32 Block : OrderBlocks(Models, Blocks, GroupSetup, MarginSec, Label))
			{
				Sequence[Side].Append(Blocks[Block].GetData(), Blocks[Block].Num());
			}
			Tardiness += Label.Tardiness;
			Finish = FMath::Max(Finish, Label.Finish);
		}
		const bool bBetter = !bFound || (Tardiness != BestTardiness ? Tardiness < BestTardiness
			: Finish != BestFinish ? Finish < BestFinish : Division.Value < BestValue);
		if (bBetter)
		{
			bFound = true;
			BestTardiness = Tardiness;
			BestFinish = Finish;
			BestValue = Division.Value;
			BestSequence[0] = MoveTemp(Sequence[0]);
			BestSequence[1] = MoveTemp(Sequence[1]);
		}
	}
	if (!bFound)
	{
		return nullptr;
	}

	// 3) 차량별 병목 셀과 예상 시작 시각
	TSharedPtr<FCELLOSimBottleneckPlan> Plan = MakeShared<FCELLOSimBottleneckPlan>();
	Plan->Positions.Init(1e12, VehicleCount);
	Plan->Cells.Init(INDEX_NONE, VehicleCount);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TArray<FJob>& Sequence = BestSequence[Side];
		double Time = Sequence[0].Head;
		for (const FJob& Job : Sequence)
		{
			if (Job.Model != Sequence[0].Model)
			{
				break;
			}
			Time = FMath::Min(Time, Job.Head);
		}
		int32 Previous = INDEX_NONE;
		for (const FJob& Job : Sequence)
		{
			if (Previous != INDEX_NONE)
			{
				Time += Setup[Previous][Job.Model];
			}
			Time = FMath::Max(Time, Job.Head);
			Plan->Cells[Job.Vehicle] = BottleneckCells[Side];
			Plan->Positions[Job.Vehicle] = Time;
			Time += Job.Work;
			Previous = Job.Model;
		}
	}
	return Plan;
}
