#include "CELLORunReporter.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOReport, Log, All);

namespace
{
	constexpr int32 MaxBatch = 200;
	constexpr double MaxRetryDelay = 2.0;     // 서버는 보고가 10초 끊기면 실행을 중단으로 본다
}

FCELLORunReporter::FCELLORunReporter(const FString& BaseUrl, const FString& InRunId)
	: Client(BaseUrl)
	, RunId(InRunId)
{
}

void FCELLORunReporter::Tick(double RealSeconds, double SimTime, bool bPaused, float Speed, bool bFinished)
{
	RetryDelay -= RealSeconds;
	SinceBatch += RealSeconds;
	if (bSending || RetryDelay > 0.0 || State == EState::Done || State == EState::Rejected)
	{
		return;
	}

	const FCELLOJsonResponseDelegate Callback = FCELLOJsonResponseDelegate::CreateSP(this, &FCELLORunReporter::OnResponse);
	if (State == EState::Starting)
	{
		bSending = true;
		Client.PostStart(RunId, Callback);
		return;
	}
	if (State == EState::Reporting && BatchSize == INDEX_NONE)
	{
		// 줄에 있는 사건은 모두 확정된 것이라 바로 보낸다.
		if (bFinished)
		{
			EndTime = FMath::Max(SimTime, Events.IsEmpty() ? 0.0 : Events.Last().Time);
		}
		const double Until = FMath::Max(SimTime, Events.IsEmpty() ? 0.0 : Events.Last().Time);
		const int32 Ready = Events.Num() - NextEvent;
		if (bFinished && NextEvent == Events.Num())
		{
			State = EState::Completing;
		}
		else if (Ready >= MaxBatch || bFinished || SinceBatch >= (bPaused ? 2.0 : 1.0))
		{
			// 사건이 없어도 빈 묶음을 보내 연결이 살아 있음을 알린다.
			BatchSize = FMath::Min(Ready, MaxBatch);
			BatchTime = Ready > MaxBatch ? Events[NextEvent + BatchSize - 1].Time : Until;
			BatchSpeed = Speed;
			bBatchPaused = bPaused;
			SinceBatch = 0.0;
		}
		else
		{
			return;
		}
	}

	bSending = true;
	if (State == EState::Completing)
	{
		Client.PostComplete(RunId, Seq - 1, EndTime, Callback);
	}
	else
	{
		Client.PostRunActuals(RunId, Seq, MakeArrayView(Events).Slice(NextEvent, BatchSize), BatchTime, bBatchPaused, BatchSpeed, Callback);
	}
}

void FCELLORunReporter::OnResponse(bool bSuccess, const FString& Body)
{
	bSending = false;
	const bool bInvalidState = !bSuccess && Body.Contains(TEXT("INVALID_STATE"));
	if (bInvalidState && State == EState::Reporting)
	{
		// 서버는 마지막 차 출고를 받으면 스스로 실행을 닫는다. 그 뒤의 빈 AGV 복귀 사건은 거절된다.
		// 완료를 한 번 물어 서버 상태를 확인한다. COMPLETED면 정상 종료, 아니면(웹에서 중지 등) 거절로 본다.
		bClosedByServer = true;
		BatchSize = INDEX_NONE;
		if (EndTime <= 0.0)
		{
			EndTime = Events.IsEmpty() ? 0.0 : Events.Last().Time;
		}
		State = EState::Completing;
		UE_LOG(LogCELLOReport, Log, TEXT("%s: 서버가 실행을 먼저 닫았습니다(seq %d 거절). 상태를 확인합니다"), *RunId, Seq);
		return;
	}
	// 시작·완료는 처리됐는데 응답만 잃었을 수 있다. 다시 보내 INVALID_STATE가 오면 이미 처리된 것으로 본다.
	if (!bSuccess && !bInvalidState)
	{
		++Failures;
		RetryDelay = FMath::Min(static_cast<double>(Failures), MaxRetryDelay);
		UE_LOG(LogCELLOReport, Warning, TEXT("%s: 전송 실패 %d번째(단계 %d, seq %d). %.0f초 뒤 다시 보냅니다. %s"),
			*RunId, Failures, static_cast<int32>(State), Seq, RetryDelay, *Body.Left(200));
		return;
	}

	Failures = 0;
	switch (State)
	{
	case EState::Starting:
		UE_LOG(LogCELLOReport, Log, TEXT("%s: 시작을 알렸습니다"), *RunId);
		State = EState::Reporting;
		break;
	case EState::Reporting:
		NextEvent += BatchSize;
		BatchSize = INDEX_NONE;
		++Seq;
		break;
	case EState::Completing:
		if (bClosedByServer && !Body.Contains(TEXT("COMPLETED")))
		{
			State = EState::Rejected;
			UE_LOG(LogCELLOReport, Error, TEXT("%s: 서버에서 완료가 아닌 상태로 끝난 실행이라 보고를 멈춥니다. %s"), *RunId, *Body.Left(200));
			break;
		}
		UE_LOG(LogCELLOReport, Log, TEXT("%s: 완료를 알렸습니다. 사건 %d개, 묶음 %d개, 끝 시각 %.0f초"), *RunId, Events.Num(), Seq - 1, EndTime);
		State = EState::Done;
		break;
	default:
		break;
	}
}
