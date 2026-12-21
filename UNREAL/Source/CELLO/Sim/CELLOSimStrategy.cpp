#include "CELLOSimStrategy.h"

namespace CELLOSimStrategy
{
	const TCHAR* const RuleSetVersion = TEXT("0.3.0-draft");

	static const TMap<FString, TArray<FString>>& KnownParams()
	{
		static const TMap<FString, TArray<FString>> Known = {
			{ TEXT("FIFO"), { } },
			{ TEXT("MAKESPAN"), { TEXT("bnSetup"), TEXT("priority"), TEXT("window"), TEXT("bnTarget"), TEXT("acceptLongest") } },
			{ TEXT("SLACK"), { TEXT("priority"), TEXT("accept") } },
			{ TEXT("SETUP"), { TEXT("campaignMax"), TEXT("switchBy"), TEXT("acceptSame"), TEXT("guardSlackSec"), TEXT("cellTolSec") } },
			{ TEXT("BALANCE"), { } },
		};
		return Known;
	}

	bool Validate(const FCELLOSimStrategySpec& Spec, FString& OutError)
	{
		const TArray<FString>* Names = KnownParams().Find(Spec.StrategyId);
		if (!Names)
		{
			OutError = FString::Printf(TEXT("알 수 없는 전략: %s"), *Spec.StrategyId);
			return false;
		}
		if (Spec.RuleSetVersion != RuleSetVersion)
		{
			OutError = FString::Printf(TEXT("규칙 버전이 다릅니다(지시서 %s, Unreal %s). 실행을 거부합니다"), *Spec.RuleSetVersion, RuleSetVersion);
			return false;
		}
		for (const TPair<FString, double>& Param : Spec.Params)
		{
			// 공통 파라미터 maxWip, urgentFirst는 모든 전략이 받는다.
			if (Param.Key != TEXT("maxWip") && Param.Key != TEXT("urgentFirst") && !Names->Contains(Param.Key))
			{
				OutError = FString::Printf(TEXT("전략 %s가 모르는 파라미터: %s"), *Spec.StrategyId, *Param.Key);
				return false;
			}
		}
		return true;
	}
}

int32 FCELLOSimStrategy::Cmp(double X, double Y)
{
	return FMath::Abs(X - Y) <= CELLOSimStrategy::Eps ? 0 : (X < Y ? -1 : 1);
}

int32 FCELLOSimStrategy::Earliest(const TArray<FCELLOSimQueued>& Queue)
{
	int32 Best = INDEX_NONE;
	for (int32 I = 0; I < Queue.Num(); ++I)
	{
		if (Best == INDEX_NONE)
		{
			Best = I;
			continue;
		}
		const int32 C = Cmp(Queue[I].ArrivedAt, Queue[Best].ArrivedAt);
		if (C < 0 || (C == 0 && Queue[I].Seq < Queue[Best].Seq))
		{
			Best = I;
		}
	}
	return Best;
}

static int32 IntCompare(int32 A, int32 B)
{
	return A < B ? -1 : (A > B ? 1 : 0);
}

int32 FCELLOSimStrategy::CompareVehicles(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B)
{
	if (A.bRequired != B.bRequired)
	{
		return A.bRequired ? -1 : 1;
	}
	if (A.bRequired)
	{
		// 필수 주문끼리는 납기 여유가 작은 차부터(전략과 무관).
		const int32 R = Cmp(A.VehicleSlack, B.VehicleSlack);
		return R != 0 ? R : IntCompare(A.Seq, B.Seq);
	}
	if (UrgentFirst())
	{
		const bool bUrgentA = A.VehicleSlack < 0.0;
		const bool bUrgentB = B.VehicleSlack < 0.0;
		if (bUrgentA != bUrgentB)
		{
			return bUrgentA ? -1 : 1;
		}
		if (bUrgentA)
		{
			const int32 C = Cmp(A.VehicleSlack, B.VehicleSlack);
			if (C != 0)
			{
				return C;
			}
		}
	}
	const int32 C = VehiclePrimary(A, B);
	return C != 0 ? C : IntCompare(A.Seq, B.Seq);
}

int32 FCELLOSimStrategy::CompareCells(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B)
{
	// 필수 주문 차량은 전략과 무관하게 가장 빨리 끝나는 셀로 보낸다.
	const int32 C = A.bRequired ? Cmp(A.F, B.F) : CellPrimary(A, B);
	return C != 0 ? C : Tie(A, B);
}

int32 FCELLOSimStrategy::Tie(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B)
{
	int32 C = Cmp(A.WaitBefore, B.WaitBefore);
	if (C != 0)
	{
		return C;
	}
	C = IntCompare(A.Setup > 0.0 ? 1 : 0, B.Setup > 0.0 ? 1 : 0);
	if (C != 0)
	{
		return C;
	}
	C = Cmp(A.Distance, B.Distance);
	return C != 0 ? C : IntCompare(A.Cell, B.Cell);
}

namespace
{
	/** 비교 기준안. 계획 줄 순서, 즉시 투입, 공통 동점 규칙, 먼저 온 차. */
	class FFifo : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;
		virtual bool StrictOrder() const override { return true; }
		virtual bool UrgentFirst() const override { return false; }
	};

	/** 생산성: 병목 셀의 셋업이 적은 차 먼저, 같으면 남은 총 작업이 긴 차(LRPT). 투입 게이트 bnTarget. */
	class FMakespan : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;

		virtual bool MayRelease(const ICELLOSimStrategyView& InView) override
		{
			View = &InView;
			const double Target = Spec.Param(TEXT("bnTarget"), 0);
			if (Target <= 0.0)
			{
				return true;
			}
			const FString Bn = InView.BottleneckType();
			return InView.InFlowAt(Bn) < Target * InView.CapacityAt(Bn);
		}

		virtual TArray<int32> ReleasePool(const TArray<int32>& Pending, const ICELLOSimStrategyView& InView) override
		{
			const int32 K = static_cast<int32>(Spec.Param(TEXT("window"), 0));
			if (K > 0 && Pending.Num() > K)
			{
				return TArray<int32>(Pending.GetData(), K);
			}
			return Pending;
		}

		virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			if (Spec.Param(TEXT("bnSetup"), 1) == 1.0 && View)
			{
				const int32 C = Cmp(View->BottleneckSetup(LastModel, A.Model), View->BottleneckSetup(LastModel, B.Model));
				if (C != 0)
				{
					return C;
				}
			}
			return Spec.Param(TEXT("priority"), 1) == 1.0 ? Cmp(B.TotalWork, A.TotalWork) : 0;
		}

		virtual void OnRelease(const FString& Model) override { LastModel = Model; }
		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override { return Cmp(A.F, B.F); }

		virtual int32 PickQueued(const FString& CellLastModel, const TArray<FCELLOSimQueued>& Queue) override
		{
			if (Spec.Param(TEXT("acceptLongest"), 0) == 0.0)
			{
				return Earliest(Queue);
			}
			int32 Best = 0;
			for (int32 I = 1; I < Queue.Num(); ++I)
			{
				const int32 C = Cmp(Queue[Best].Work, Queue[I].Work);
				if (C > 0 || (C == 0 && Cmp(Queue[I].ArrivedAt, Queue[Best].ArrivedAt) < 0))
				{
					Best = I;
				}
			}
			return Best;
		}

	private:
		const ICELLOSimStrategyView* View = nullptr;
		FString LastModel;
	};

	/** 납기 안정성: 납기 여유(또는 임계비율)가 작은 차 먼저, 셀 수락도 여유가 작은 차 먼저. */
	class FSlack : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;

		virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			return Spec.Param(TEXT("priority"), 0) == 1.0 ? Cmp(A.CriticalRatio, B.CriticalRatio) : Cmp(A.VehicleSlack, B.VehicleSlack);
		}
		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override { return Cmp(A.F, B.F); }

		virtual int32 PickQueued(const FString& CellLastModel, const TArray<FCELLOSimQueued>& Queue) override
		{
			if (Spec.Param(TEXT("accept"), 1) == 0.0)
			{
				return Earliest(Queue);
			}
			int32 Best = 0;
			for (int32 I = 1; I < Queue.Num(); ++I)
			{
				const int32 C = Cmp(Queue[I].Slack, Queue[Best].Slack);
				if (C < 0 || (C == 0 && Cmp(Queue[I].ArrivedAt, Queue[Best].ArrivedAt) < 0))
				{
					Best = I;
				}
			}
			return Best;
		}
	};

	/** 셋업 감소: 차종 캠페인으로 같은 차종을 이어서 투입하고, 셋업 없는 셀·같은 차종 차를 선호한다. */
	class FSetupMin : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;

		virtual TArray<int32> ReleasePool(const TArray<int32>& Pending, const ICELLOSimStrategyView& View) override
		{
			const int32 Max = static_cast<int32>(Spec.Param(TEXT("campaignMax"), 12));
			bool bHas = false;
			for (const int32 K : Pending)
			{
				if (View.ModelOf(K) == Campaign)
				{
					bHas = true;
					break;
				}
			}
			if (Campaign.IsEmpty() || Count >= Max || !bHas)
			{
				Campaign = Spec.Param(TEXT("switchBy"), 0) == 1.0 ? LargestGroup(Pending, View) : View.ModelOf(Pending[0]);
				Count = 0;
			}
			const double Guard = Spec.Param(TEXT("guardSlackSec"), 0);
			TArray<int32> Pool;
			for (const int32 K : Pending)
			{
				if (View.ModelOf(K) == Campaign || View.SlackNow(K) < Guard)
				{
					Pool.Add(K);
				}
			}
			return Pool;
		}

		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			const double Tol = Spec.Param(TEXT("cellTolSec"), 1200);
			if (FMath::Abs(A.F - B.F) <= Tol)
			{
				const int32 C = (A.Setup > 0.0 ? 1 : 0) - (B.Setup > 0.0 ? 1 : 0);
				if (C != 0)
				{
					return C < 0 ? -1 : 1;
				}
			}
			return Cmp(A.F, B.F);
		}

		virtual int32 PickQueued(const FString& CellLastModel, const TArray<FCELLOSimQueued>& Queue) override
		{
			if (Spec.Param(TEXT("acceptSame"), 1) == 0.0)
			{
				return Earliest(Queue);
			}
			int32 Best = INDEX_NONE;
			for (int32 I = 0; I < Queue.Num(); ++I)
			{
				if (Queue[I].Model != CellLastModel)
				{
					continue;
				}
				if (Best == INDEX_NONE || Cmp(Queue[I].ArrivedAt, Queue[Best].ArrivedAt) < 0)
				{
					Best = I;
				}
			}
			return Best != INDEX_NONE ? Best : Earliest(Queue);
		}

		virtual void OnRelease(const FString& Model) override
		{
			if (Model == Campaign)
			{
				++Count;
			}
		}

	private:
		/** 대기 차량이 가장 많은 차종. 같으면 먼저 나온 차종(삽입 순서). */
		static FString LargestGroup(const TArray<int32>& Pending, const ICELLOSimStrategyView& View)
		{
			TArray<FString> Order;
			TMap<FString, int32> Counts;
			for (const int32 K : Pending)
			{
				const FString Model = View.ModelOf(K);
				if (!Counts.Contains(Model))
				{
					Order.Add(Model);
				}
				++Counts.FindOrAdd(Model);
			}
			FString Best;
			for (const FString& Model : Order)
			{
				if (Best.IsEmpty() || Counts[Model] > Counts[Best])
				{
					Best = Model;
				}
			}
			return Best;
		}

		FString Campaign;
		int32 Count = 0;
	};

	/** 보조: 같은 종류 셀 중 누적 배정 작업이 적은 셀 먼저. */
	class FBalance : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;
		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			const int32 C = Cmp(A.CellAssigned, B.CellAssigned);
			return C != 0 ? C : Cmp(A.F, B.F);
		}
	};
}

TSharedPtr<FCELLOSimStrategy> CELLOSimStrategy::Create(const FCELLOSimStrategySpec& Spec, FString& OutError)
{
	if (!Validate(Spec, OutError))
	{
		return nullptr;
	}
	if (Spec.StrategyId == TEXT("FIFO")) return MakeShared<FFifo>(Spec);
	if (Spec.StrategyId == TEXT("MAKESPAN")) return MakeShared<FMakespan>(Spec);
	if (Spec.StrategyId == TEXT("SLACK")) return MakeShared<FSlack>(Spec);
	if (Spec.StrategyId == TEXT("SETUP")) return MakeShared<FSetupMin>(Spec);
	return MakeShared<FBalance>(Spec);
}
