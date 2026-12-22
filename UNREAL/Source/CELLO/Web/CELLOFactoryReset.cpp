#include "CELLOFactoryReset.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

bool UCELLOFactoryReset::ShouldCreateSubsystem(UObject* Outer) const
{
	FString RunId;
	return Super::ShouldCreateSubsystem(Outer) && FParse::Value(FCommandLine::Get(), TEXT("CELLORunId="), RunId) && RunId == TEXT("WAIT");
}

void UCELLOFactoryReset::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player && Player->WasInputKeyJustPressed(EKeys::F10))
	{
		Player->RestartLevel();
	}
}

TStatId UCELLOFactoryReset::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCELLOFactoryReset, STATGROUP_Tickables);
}
