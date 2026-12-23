// v0.5 MAKESPAN bnPlan: 병목 공정(셀 2개)의 차량 나눔·순서를 시작할 때 한 번 정한다. Java BottleneckPlan과 같은 계산이다.
//  1) 차종마다 "셀1만 / 셀2만 / 둘 다"를 나열해 분할 하한을 구한다.
//  2) 하한의 (1 + Slack) 이하인 나눔 중 값이 작은 Top개를 보며, 셀마다 차종 덩어리 순서를
//     (예상 지연 합 -> 예상 완료 -> 병목 끝 -> 셋업) 최소로 고른다. 덩어리 안은 납기 순이다.
//  3) 결과는 차량마다 병목 셀과 예상 병목 시작 시각이다. 투입·셀 수락 순위와 병목 셀 선택에 쓴다.
// 계획은 휴리스틱이다(최적 보장 없음). 만들 수 없으면 v0.4 규칙으로 돌아간다.
#pragma once

#include "CoreMinimal.h"

class FCELLOSimBottleneckPlan
{
public:
	/** 병목 공정을 지나는 차량 하나. Head는 병목 시작까지, Tail은 병목 뒤의 최소 시간이다(이동 포함, 셋업·대기 제외). */
	struct FJob
	{
		int32 Vehicle = 0;
		int32 Model = 0;
		double Head = 0.0;
		double Work = 0.0;
		double Tail = 0.0;
		double Due = 0.0;

		bool operator==(const FJob& Other) const
		{
			return Vehicle == Other.Vehicle && Model == Other.Model && Head == Other.Head && Work == Other.Work && Tail == Other.Tail && Due == Other.Due;
		}
	};

	/**
	 * 마지막으로 만든 계획과 그때의 입력. 화면용 계산과 실행 코어처럼 같은 계획을 이어서 만들 때 한 번만 계산한다.
	 * 입력이 하나라도 다르면 다시 계산한다. 계획은 만든 뒤 바뀌지 않으므로 여러 코어가 함께 읽어도 된다.
	 */
	struct FMemo
	{
		bool bValid = false;
		TArray<FJob> Jobs;
		TArray<TArray<double>> Setup;
		TArray<int32> BottleneckCells;
		int32 VehicleCount = 0;
		double MarginSec = 0.0;
		double Slack = 0.0;
		int32 Top = 0;
		/** 계획을 만들 수 없던 입력이면 nullptr이다. */
		TSharedPtr<FCELLOSimBottleneckPlan> Plan;
	};

	/**
	 * Setup[A][B]는 차종 A 다음 B의 셋업(두 셀 공통), BottleneckCells는 병목 셀 번호 2개, VehicleCount는 전체 차량 수.
	 * 셀이 2개가 아니거나 차종이 12개를 넘거나 나눌 수 없으면 nullptr.
	 */
	static TSharedPtr<FCELLOSimBottleneckPlan> Make(const TArray<FJob>& Jobs, const TArray<TArray<double>>& Setup,
		const TArray<int32>& BottleneckCells, int32 VehicleCount, double MarginSec, double Slack, int32 Top);

	/** Make와 같은 결과. 입력이 Memo와 모두 같으면 계산하지 않고 Memo의 계획을 준다. */
	static TSharedPtr<FCELLOSimBottleneckPlan> MakeOnce(FMemo& Memo, const TArray<FJob>& Jobs, const TArray<TArray<double>>& Setup,
		const TArray<int32>& BottleneckCells, int32 VehicleCount, double MarginSec, double Slack, int32 Top);

	/** 차량의 예상 병목 시작 시각(초). 병목을 지나지 않는 차량은 1e12. */
	double GetPosition(int32 Vehicle) const { return Positions[Vehicle]; }
	/** 차량의 병목 셀 번호. 병목을 지나지 않는 차량은 INDEX_NONE. */
	int32 GetCell(int32 Vehicle) const { return Cells[Vehicle]; }

private:
	TArray<double> Positions;
	TArray<int32> Cells;
};
