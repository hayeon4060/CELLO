// 실행 하나의 시작·실적·완료를 MES에 순서대로 보낸다 (docs/05 §7, docs/06 §5).
// 사건과 시각은 계산기(FCELLOSimCore) 값이고, 화면 시계는 "언제 보낼지"만 정한다.
#pragma once

#include "CoreMinimal.h"
#include "../Sim/CELLOMesClient.h"

class FCELLORunReporter : public TSharedFromThis<FCELLORunReporter>
{
public:
	enum class EState : uint8 { Starting, Reporting, Completing, Done, Rejected };

	FCELLORunReporter(const FString& BaseUrl, const FString& InRunId, TArray<FCELLOSimEvent> InEvents, double InEndTime);

	/**
	 * 매 프레임 부른다. 요청은 한 번에 하나만 보내고, 실패하면 같은 내용을 다시 보낸다.
	 * @param bFinished 화면의 차가 모두 나갔다. 남은 사건을 보내고 완료를 알린다.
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
