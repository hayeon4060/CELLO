// 서버의 실행이 바뀌었을 때 화면이 할 일을 정한다. 엔진 없이 시험할 수 있게 FactoryRun에서 떼어 두었다.
#pragma once

#include "CoreMinimal.h"

namespace CELLORunSwitch
{
	enum class EAction : uint8
	{
		/** 그대로 둔다 */
		Keep,
		/** 레벨을 다시 열지 않고 실행만 바꾼다(ActiveId가 비었으면 기다린다) */
		Take,
		/** 레벨을 다시 열어 처음 상태에서 시작한다 */
		Reopen
	};

	/**
	 * @param RunId 지금 실행. 비었으면 기다리는 중
	 * @param ActiveId 서버가 지금 돌리라고 한 실행. 비었으면 없음
	 * @param bStarted 공장이 움직이기 시작했다(차·AGV가 처음 상태가 아니다)
	 * @param bFinished 모든 차의 작업이 끝났다
	 * @param bLoadFailed 작업지시를 쓸 수 없어 멈췄다
	 */
	inline EAction Decide(const FString& RunId, const FString& ActiveId, bool bStarted, bool bFinished, bool bLoadFailed)
	{
		if (ActiveId == RunId)
		{
			return EAction::Keep;
		}
		if (!bStarted && !bLoadFailed)
		{
			return EAction::Take;
		}
		// 서버는 마지막 차의 작업 완료를 받으면 실행을 닫는다. 화면에서는 그 차가 아직 출고 중일 수 있으니
		// 모든 차의 작업이 끝났으면 화면을 그대로 두고(출고와 AGV 복귀를 마저 보여 주고) 다음 실행을 기다린다.
		if (ActiveId.IsEmpty() && bStarted && bFinished)
		{
			return EAction::Keep;
		}
		return EAction::Reopen;
	}
}
