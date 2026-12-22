#include "CELLOSimStrategy.h"

namespace CELLOSimStrategy
{
	const TCHAR* const RuleSetVersion03 = TEXT("0.3.0-draft");
	const TCHAR* const RuleSetVersion04 = TEXT("0.4.0-draft");
	const TCHAR* const RuleSetVersion05 = TEXT("0.5.0-draft");

	/** 모든 규칙 버전이 받는 이름 */
	static const TMap<FString, TArray<FString>>& KnownParamsV03()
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

	/** 0.4 이상 지시서에서만 더 받는 이름(docs/14 §2.1). 0.3 지시서에 있으면 거부한다. */
	static const TMap<FString, TArray<FString>>& ExtraParamsV04()
	{
		static const TMap<FString, TArray<FString>> Extra = {
			{ TEXT("MAKESPAN"), { TEXT("dueGuard"), TEXT("guardMarginSec"), TEXT("bnStreams"), TEXT("bnCellTolSec") } },
			{ TEXT("SETUP"), { TEXT("dueGuard"), TEXT("guardMarginSec"), TEXT("guardSameModel") } },
			{ TEXT("BALANCE"), { TEXT("dueGuard"), TEXT("guardMarginSec"), TEXT("balanceBy"), TEXT("loadTolSec"), TEXT("cellSetupFirst") } },
		};
		return Extra;
	}

	/** 0.5 지시서에서만 더 받는 이름(docs/09 §5.2) */
	static const TMap<FString, TArray<FString>>& ExtraParamsV05()
	{
		static const TMap<FString, TArray<FString>> Extra = {
			{ TEXT("MAKESPAN"), { TEXT("bnPlan"), TEXT("planMarginSec"), TEXT("planAccept") } },
		};
		return Extra;
	}

	bool Validate(const FCELLOSimStrategySpec& Spec, FString& OutError)
	{
		const TArray<FString>* Names = KnownParamsV03().Find(Spec.StrategyId);
		if (!Names)
		{
			OutError = FString::Printf(TEXT("알 수 없는 전략: %s"), *Spec.StrategyId);
			return false;
		}
		const bool bV03 = Spec.RuleSetVersion == RuleSetVersion03;
		const bool bV05 = Spec.RuleSetVersion == RuleSetVersion05;
		if (!bV03 && !bV05 && Spec.RuleSetVersion != RuleSetVersion04)
		{
			OutError = FString::Printf(TEXT("규칙 버전이 다릅니다(지시서 %s, Unreal %s, %s, %s). 실행을 거부합니다"), *Spec.RuleSetVersion, RuleSetVersion03, RuleSetVersion04, RuleSetVersion05);
			return false;
		}
		const TArray<FString>* Extra = bV03 ? nullptr : ExtraParamsV04().Find(Spec.StrategyId);
		const TArray<FString>* ExtraV05 = bV05 ? ExtraParamsV05().Find(Spec.StrategyId) : nullptr;
		for (const TPair<FString, double>& Param : Spec.Params)
		{
			// 공통 파라미터 maxWip, urgentFirst는 모든 전략이 받는다.
			if (Param.Key != TEXT("maxWip") && Param.Key != TEXT("urgentFirst") && !Names->Contains(Param.Key)
				&& !(Extra && Extra->Contains(Param.Key)) && !(ExtraV05 && ExtraV05->Contains(Param.Key)))
			{
				OutError = FString::Printf(TEXT("전략 %s(규칙 %s)가 모르는 파라미터: %s"), *Spec.StrategyId, *Spec.RuleSetVersion, *Param.Key);
				return false;
			}
		}
		return true;
	}
}

double FCELLOSimStrategy::Param(const TCHAR* Name, double V03Default) const
{
	if (Spec.RuleSetVersion == CELLOSimStrategy::RuleSetVersion05)
	{
		const TMap<FString, double> Defaults = V05Defaults();
		if (const double* Default = Defaults.Find(Name))
		{
			return Spec.Param(Name, *Default);
		}
	}
	if (!CELLOSimStrategy::IsV03(Spec))
	{
		const double* Default = nullptr;
		const TMap<FString, double> Defaults = V04Defaults();
		Default = Defaults.Find(Name);
		if (Default)
		{
			return Spec.Param(Name, *Default);
		}
	}
	return Spec.Param(Name, V03Default);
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
	// v0.4 납기 보호: 납기 위험 차량 먼저, 그 안에서는 납기가 이른 차 먼저(같으면 전략 기준).
	if (A.bAtRisk != B.bAtRisk)
	{
		return A.bAtRisk ? -1 : 1;
	}
	if (A.bAtRisk)
	{
		const int32 R = Cmp(A.DueSec, B.DueSec);
		if (R != 0)
		{
			return R;
		}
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

		virtual TMap<FString, double> V04Defaults() const override
		{
			return { { TEXT("dueGuard"), 1.0 }, { TEXT("guardMarginSec"), 3600.0 }, { TEXT("bnStreams"), 1.0 }, { TEXT("urgentFirst"), 0.0 } };
		}

		/** v0.5: 병목 계획을 쓰고, 납기 보호는 계획이 대신한다. */
		virtual TMap<FString, double> V05Defaults() const override
		{
			return { { TEXT("bnPlan"), 1.0 }, { TEXT("dueGuard"), 0.0 }, { TEXT("planMarginSec"), 3600.0 } };
		}

		virtual bool WantsPlan() const override { return Param(TEXT("bnPlan"), 0) == 1.0; }
		virtual void SetPlan(TSharedPtr<FCELLOSimBottleneckPlan> InPlan) override { Plan = InPlan; }

		virtual bool MayRelease(const ICELLOSimStrategyView& InView) override
		{
			View = &InView;
			const double Target = Param(TEXT("bnTarget"), 0);
			if (Target <= 0.0)
			{
				return true;
			}
			const FString Bn = InView.BottleneckType();
			return InView.InFlowAt(Bn) < Target * InView.CapacityAt(Bn);
		}

		virtual TArray<int32> ReleasePool(const TArray<int32>& Pending, const ICELLOSimStrategyView& InView) override
		{
			const int32 K = static_cast<int32>(Param(TEXT("window"), 0));
			if (K > 0 && Pending.Num() > K)
			{
				return TArray<int32>(Pending.GetData(), K);
			}
			return Pending;
		}

		virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			if (Plan.IsValid())
			{
				return Cmp(Plan->GetPosition(A.Vehicle), Plan->GetPosition(B.Vehicle));
			}
			if (Param(TEXT("bnSetup"), 1) == 1.0 && View)
			{
				const FString Prev = PreviousForSetup();
				const int32 C = Cmp(View->BottleneckSetup(Prev, A.Model), View->BottleneckSetup(Prev, B.Model));
				if (C != 0)
				{
					return C;
				}
			}
			const double Priority = Param(TEXT("priority"), 1);
			if (Priority == 1.0) return Cmp(B.TotalWork, A.TotalWork);
			if (Priority == 2.0) return Johnson(A, B);
			if (Priority == 3.0) return Cmp(A.BnHead - A.BnTail, B.BnHead - B.BnTail);
			if (Priority == 4.0) return Cmp(A.BnHead, B.BnHead);
			return 0;
		}

		virtual void OnRelease(const FString& Model) override
		{
			LastModel = Model;
			if (View)
			{
				const int32 M = FMath::Max(1, View->BottleneckCells());
				while (StreamLast.Num() < M)
				{
					StreamLast.Add(FString());
				}
				StreamLast[Releases % M] = Model;
			}
			++Releases;
		}

		/** v0.4 bnCellTolSec: 셋업 없는 셀을 먼저 고르되 예상 완료가 이 값보다 늦어지면 f 최소 셀(0이면 v0.3과 같음). */
		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			// v0.5: 다음 공정이 병목이면 계획한 셀로 보낸다.
			if (Plan.IsValid() && A.BnHead == 0.0 && A.BnWork > 0.0)
			{
				const int32 Planned = Plan->GetCell(A.Vehicle);
				if ((A.Cell == Planned) != (B.Cell == Planned))
				{
					return A.Cell == Planned ? -1 : 1;
				}
			}
			const double Tol = Param(TEXT("bnCellTolSec"), 0);
			if (Tol > 0.0 && FMath::Abs(A.F - B.F) <= Tol)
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
			if (Plan.IsValid() && Param(TEXT("planAccept"), 1) == 1.0)
			{
				int32 First = 0;
				for (int32 I = 1; I < Queue.Num(); ++I)
				{
					if (Plan->GetPosition(Queue[I].Vehicle) < Plan->GetPosition(Queue[First].Vehicle))
					{
						First = I;
					}
				}
				return First;
			}
			if (Param(TEXT("acceptLongest"), 0) == 0.0)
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
		/** priority=2(실험): 병목 앞 작업이 뒤보다 짧은 차를 먼저(앞이 짧은 순), 나머지는 나중에(뒤가 긴 순) */
		static int32 Johnson(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B)
		{
			const bool bFrontA = A.BnHead < A.BnTail;
			const bool bFrontB = B.BnHead < B.BnTail;
			if (bFrontA != bFrontB)
			{
				return bFrontA ? -1 : 1;
			}
			return bFrontA ? Cmp(A.BnHead, B.BnHead) : Cmp(B.BnTail, A.BnTail);
		}

		/** bnStreams=1이면 병목 셀 수만큼의 투입 흐름 중 이번 차례 흐름의 직전 차종, 아니면 직전 투입 차종 */
		FString PreviousForSetup()
		{
			if (Param(TEXT("bnStreams"), 0) == 0.0 || !View)
			{
				return LastModel;
			}
			const int32 M = FMath::Max(1, View->BottleneckCells());
			while (StreamLast.Num() < M)
			{
				StreamLast.Add(FString());
			}
			return StreamLast[Releases % M];
		}

		TSharedPtr<FCELLOSimBottleneckPlan> Plan;
		const ICELLOSimStrategyView* View = nullptr;
		FString LastModel;
		TArray<FString> StreamLast;
		int32 Releases = 0;
	};

	/** 납기 안정성: 납기 여유(또는 임계비율)가 작은 차 먼저, 셀 수락도 여유가 작은 차 먼저. */
	class FSlack : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;

		virtual TMap<FString, double> V04Defaults() const override
		{
			return { { TEXT("priority"), 1.0 }, { TEXT("accept"), 0.0 }, { TEXT("maxWip"), 0.0 }, { TEXT("urgentFirst"), 0.0 } };
		}

		virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			return Param(TEXT("priority"), 0) == 1.0 ? Cmp(A.CriticalRatio, B.CriticalRatio) : Cmp(A.VehicleSlack, B.VehicleSlack);
		}
		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override { return Cmp(A.F, B.F); }

		virtual int32 PickQueued(const FString& CellLastModel, const TArray<FCELLOSimQueued>& Queue) override
		{
			if (Param(TEXT("accept"), 1) == 0.0)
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

		virtual TMap<FString, double> V04Defaults() const override
		{
			return { { TEXT("campaignMax"), 40.0 }, { TEXT("switchBy"), 0.0 }, { TEXT("acceptSame"), 1.0 }, { TEXT("guardSlackSec"), 0.0 }, { TEXT("cellTolSec"), 1200.0 },
				{ TEXT("dueGuard"), 1.0 }, { TEXT("guardMarginSec"), 7200.0 }, { TEXT("guardSameModel"), 1.0 } };
		}

		/** v0.4 guardSameModel=1: 후보(캠페인 + 납기 위험 차량) 중 직전 투입 차종과 같은 차를 먼저. 0이면 투입 순서. */
		virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			if (Param(TEXT("guardSameModel"), 0) == 0.0)
			{
				return 0;
			}
			const int32 Ra = A.Model == LastReleased ? 0 : 1;
			const int32 Rb = B.Model == LastReleased ? 0 : 1;
			return Ra < Rb ? -1 : (Ra > Rb ? 1 : 0);
		}

		virtual TArray<int32> ReleasePool(const TArray<int32>& Pending, const ICELLOSimStrategyView& View) override
		{
			const int32 Max = static_cast<int32>(Param(TEXT("campaignMax"), 12));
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
				Campaign = Param(TEXT("switchBy"), 0) == 1.0 ? LargestGroup(Pending, View) : View.ModelOf(Pending[0]);
				Count = 0;
			}
			const double Guard = Param(TEXT("guardSlackSec"), 0);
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
			const double Tol = Param(TEXT("cellTolSec"), 1200);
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
			if (Param(TEXT("acceptSame"), 1) == 0.0)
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
			LastReleased = Model;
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
		FString LastReleased;
		int32 Count = 0;
	};

	/** 보조: 같은 종류 셀 중 누적 배정이 적은 셀 먼저. v0.4는 점유(작업+셋업) 기준과 허용 오차, 셋업 없는 셀 우선을 더한다. */
	class FBalance : public FCELLOSimStrategy
	{
	public:
		using FCELLOSimStrategy::FCELLOSimStrategy;

		virtual TMap<FString, double> V04Defaults() const override
		{
			return { { TEXT("balanceBy"), 2.0 }, { TEXT("loadTolSec"), 3600.0 }, { TEXT("cellSetupFirst"), 1.0 }, { TEXT("dueGuard"), 1.0 }, { TEXT("guardMarginSec"), 14400.0 }, { TEXT("urgentFirst"), 0.0 } };
		}

		virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) override
		{
			const int32 By = static_cast<int32>(Param(TEXT("balanceBy"), 1));
			if (By == 0)
			{
				const int32 C = A.CellAssignedCount < B.CellAssignedCount ? -1 : (A.CellAssignedCount > B.CellAssignedCount ? 1 : 0);
				return C != 0 ? C : Cmp(A.F, B.F);
			}
			const double La = A.CellAssigned + (By == 2 ? A.CellAssignedSetup : 0.0);
			const double Lb = B.CellAssigned + (By == 2 ? B.CellAssignedSetup : 0.0);
			if (FMath::Abs(La - Lb) > Param(TEXT("loadTolSec"), 0) + CELLOSimStrategy::Eps)
			{
				return La < Lb ? -1 : 1;
			}
			if (Param(TEXT("cellSetupFirst"), 0) != 0.0)
			{
				const int32 C = (A.Setup > 0.0 ? 1 : 0) - (B.Setup > 0.0 ? 1 : 0);
				if (C != 0)
				{
					return C < 0 ? -1 : 1;
				}
			}
			return Cmp(A.F, B.F);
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
