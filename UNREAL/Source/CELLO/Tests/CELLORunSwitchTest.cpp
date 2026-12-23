// 실행이 바뀔 때 레벨을 다시 열지 정하는 규칙 시험.
//  CELLO.Factory.RunSwitch  움직이기 시작한 공장은 반드시 레벨을 다시 열고, 시작 전이면 실행만 바꾼다
#include "Misc/AutomationTest.h"
#include "../Factory/CELLORunSwitch.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCELLORunSwitchTest, "CELLO.Factory.RunSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCELLORunSwitchTest::RunTest(const FString& Parameters)
{
	using namespace CELLORunSwitch;
	const FString None, A(TEXT("R-20261222-001")), B(TEXT("R-20261222-002"));

	TestTrue(TEXT("같은 실행의 알림이 여러 번 와도 그대로"), Decide(A, A, true, false, false) == EAction::Keep);
	TestTrue(TEXT("기다리는 중에 할 일이 없으면 그대로"), Decide(None, None, false, false, false) == EAction::Keep);
	TestTrue(TEXT("기다리는 중이면 바로 받음"), Decide(None, A, false, false, false) == EAction::Take);
	TestTrue(TEXT("시작 전이면 실행만 바꿈"), Decide(A, B, false, false, false) == EAction::Take);
	TestTrue(TEXT("시작 전에 닫히면 기다림"), Decide(A, None, false, false, false) == EAction::Take);
	TestTrue(TEXT("도는 중에 바뀌면 레벨을 다시 엶"), Decide(A, B, true, false, false) == EAction::Reopen);
	TestTrue(TEXT("도는 중에 멈추면 레벨을 다시 엶"), Decide(A, None, true, false, false) == EAction::Reopen);
	TestTrue(TEXT("끝난 공장도 새 실행은 레벨을 다시 엶"), Decide(A, B, true, true, false) == EAction::Reopen);
	TestTrue(TEXT("끝나서 닫힌 것은 화면을 둠"), Decide(A, None, true, true, false) == EAction::Keep);
	TestTrue(TEXT("작업지시를 못 쓴 뒤에는 레벨을 다시 엶"), Decide(A, B, false, false, true) == EAction::Reopen);
	return true;
}

#endif
