// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#include "BTTask_CNGoliathGrab.h"
#include "BiometricsComponent.h"
#include "CNCheckpointSubsystem.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "StateAIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "GameFramework/Pawn.h"

#define LOCTEXT_NAMESPACE "ColdNeonGoliath"

namespace CNGoliathGrab
{
	struct FGrabMemory
	{
		float TimeLeft;
		bool bWindingUp;
	};

	/** Player out of reach (up on a catwalk): stare this long before trying to get closer again. */
	constexpr float OutOfReachWait = 0.5f;
}

UBTTask_CNGoliathGrab::UBTTask_CNGoliathGrab()
{
	NodeName = TEXT("CN Goliath Grab");
	bNotifyTick = true;
}

uint16 UBTTask_CNGoliathGrab::GetInstanceMemorySize() const
{
	return sizeof(CNGoliathGrab::FGrabMemory);
}

FString UBTTask_CNGoliathGrab::GetStaticDescription() const
{
	return FString::Printf(TEXT("Wind up %.1f s, then grab within %.0f cm = Terminated"), WindUpSeconds, GrabRange);
}

bool UBTTask_CNGoliathGrab::CanGrab(const AStateAIController& Controller) const
{
	const AActor* Target = Controller.TargetPlayer;
	const UBiometricsComponent* Bio = IsValid(Target) ? Target->FindComponentByClass<UBiometricsComponent>() : nullptr;
	if (!Bio || Bio->bHasPassedOut || !Controller.IsWithinGrabReach(*Target, GrabRange)) return false;

	// The rule the player must be able to trust: hidden with a silent pulse is always safe.
	return Bio->bIsHiding ? Bio->GetPulseRadius() > 0.0f : Controller.LineOfSightTo(Target);
}

EBTNodeResult::Type UBTTask_CNGoliathGrab::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	if (!Controller || !Controller->GetPawn() || !IsValid(Controller->TargetPlayer)) return EBTNodeResult::Failed;

	CNGoliathGrab::FGrabMemory* Memory = reinterpret_cast<CNGoliathGrab::FGrabMemory*>(NodeMemory);
	Memory->bWindingUp = CanGrab(*Controller);
	Memory->TimeLeft = Memory->bWindingUp ? WindUpSeconds : CNGoliathGrab::OutOfReachWait;

	if (Memory->bWindingUp)
	{
		Controller->StopMovement();
		Controller->TriggerPawnCombatEvent(FName("OnGrabWindUp"));
		UE_LOG(LogCNAI, Log, TEXT("%s winds up a grab (%.1f s)"), *GetNameSafe(Controller->GetPawn()), WindUpSeconds);
		UCNMessageSubsystem::SendHUD(Controller, LOCTEXT("GrabWindUp", "UNIT-93 IS REACHING FOR YOU. RUN"), ECNMessageSeverity::Alert, 1.5f);
	}
	return EBTNodeResult::InProgress;
}

void UBTTask_CNGoliathGrab::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	CNGoliathGrab::FGrabMemory* Memory = reinterpret_cast<CNGoliathGrab::FGrabMemory*>(NodeMemory);
	Memory->TimeLeft -= DeltaSeconds;
	if (Memory->TimeLeft > 0.0f) return;

	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	if (Memory->bWindingUp && Controller)
	{
		if (CanGrab(*Controller))
		{
			Controller->TriggerPawnCombatEvent(FName("OnPerformAttack"));
			UE_LOG(LogCNAI, Log, TEXT("%s grabbed the player"), *GetNameSafe(Controller->GetPawn()));
			if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(Controller))
			{
				Checkpoints->TriggerFail(ECNFailState::Terminated, Controller->GetPawn());
			}
		}
		else
		{
			UE_LOG(LogCNAI, Log, TEXT("%s missed the grab"), *GetNameSafe(Controller->GetPawn()));
		}
	}

	// Always a success: the tree starts over and chases again if the player is still the target.
	FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
}

#undef LOCTEXT_NAMESPACE
