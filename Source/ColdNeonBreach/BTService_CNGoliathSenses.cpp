// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#include "BTService_CNGoliathSenses.h"
#include "BiometricsComponent.h"
#include "StateAIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"

UBTService_CNGoliathSenses::UBTService_CNGoliathSenses()
{
	NodeName = TEXT("CN Goliath Senses");
	Interval = 0.2f;
	RandomDeviation = 0.0f;
}

FString UBTService_CNGoliathSenses::GetStaticDescription() const
{
	return FString::Printf(TEXT("%s\nHears the pulse within %.0f cm. Speed %.0f / %.0f / %.0f"),
		*Super::GetStaticDescription(), HeardCloseRange, PatrolSpeed, SearchSpeed, ChaseSpeed);
}

void UBTService_CNGoliathSenses::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AStateAIController* Controller = Cast<AStateAIController>(OwnerComp.GetAIOwner());
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn) return;

	APawn* Player = UGameplayStatics::GetPlayerPawn(Pawn, 0);
	UBiometricsComponent* Bio = Player ? Player->FindComponentByClass<UBiometricsComponent>() : nullptr;

	bool bHasPlayer = false;
	if (Bio && !Bio->bHasPassedOut)
	{
		const bool bSeen = !Bio->bIsHiding && Controller->AIPerceptionComp
			&& Controller->AIPerceptionComp->HasActiveStimulus(*Player, UAISense::GetSenseID<UAISense_Sight>());

		// A pulse through a wall is a search, not a sighting. A hiding spot does not count as a wall.
		const bool bHeardClose = Bio->GetPulseRadius() > 0.0f
			&& Controller->IsWithinGrabReach(*Player, HeardCloseRange)
			&& (Bio->bIsHiding || Controller->LineOfSightTo(Player));

		bHasPlayer = bSeen || bHeardClose;
	}

	if (bHasPlayer)
	{
		Controller->UpdateBrainTarget(Player, Bio);
	}
	else
	{
		const bool bGoneAtOnce = !Bio || Bio->bHasPassedOut || Bio->bIsHiding;
		if (bGoneAtOnce || Pawn->GetWorld()->GetTimeSeconds() - Controller->LastTargetTime >= LoseTargetSeconds)
		{
			Controller->LoseBrainTarget();
		}
	}

	const ACharacter* Character = Cast<ACharacter>(Pawn);
	if (UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr)
	{
		Movement->MaxWalkSpeed = Controller->TargetPlayer ? ChaseSpeed
			: (Controller->bIsInvestigating ? SearchSpeed : PatrolSpeed);
	}
}
