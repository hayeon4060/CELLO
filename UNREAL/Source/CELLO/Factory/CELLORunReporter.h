// 실행 하나의 시작·실적·완료를 MES에 순서대로 보낸다 (docs/05 §7, docs/06 §5).
// 보내는 것은 실행 중에 코어(FCELLOSimCore)가 확정한 사건이다. 화면이 완료를 알려 준 뒤의 시각이라 화면 지연이 들어 있다.
#pragma once

#include "CoreMinimal.h"
#include "../Sim/CELLOMesClient.h"

class FCELLORunReporter : public TSharedFromThis<FCELLORunReporter>
{
public:
	enum class EState : uint8 { Starting, Reporting, Completing, Done, Rejected };

	FCELLORunReporter(const FString& BaseUrl, const FString& InRunId);

	/** 코어가 방금 확정한 사건을 보낼 줄에 넣는다. 시각 순서대로 넣어야 한다. */
	void Add(const FCELLOSimEvent& Event) { Events.Add(Event); }

	/**
	 * 매 프레임 부른다. 요청은 한 번에 하나만 보내고, 실패하면 같은 내용을 다시 보낸다.
	 * @param SimTime 코어 시각(초). 묶음의 기준 시각이고, 끝났을 때는 실행의 끝 시각이 된다.
	 * @param bFinished 코어와 화면이 모두 끝났다. 남은 사건을 보내고 완료를 알린다. 이 뒤로는 Add를 부르지 않는다.
	 */
	void Tick(double RealSeconds, double SimTime, bool bPaused, float Speed, bool bFinished);

	EState GetState() const { return State; }
	/** 이어서 실패한 횟수. 성공하면 0. */
	int32 GetFailures() const { return Failures; }

private:
	void OnResponse(bool bSuccess, const FString& Body);

	FCELLOMesClient Client;
	FString RunId;
	TArray<FCELLOSimEvent> Events;
	double EndTime = 0.0;

	EState State = EState::Starting;
	bool bSending = false;
	/** 서버가 실적을 거절했다(이미 닫힌 실행). 완료를 물어 정상 종료인지 확인하는 중이다. */
	bool bClosedByServer = false;
	int32 Failures = 0;
	double RetryDelay = 0.0;
	double SinceBatch = 0.0;

	/** 보내는 중인 묶음. 다시 보낼 때 내용이 바뀌지 않게 성공할 때까지 그대로 둔다. */
	int32 Seq = 1;
	int32 NextEvent = 0;
	int32 BatchSize = INDEX_NONE;
	double BatchTime = 0.0;
	float BatchSpeed = 1.f;
	bool bBatchPaused = false;
};
