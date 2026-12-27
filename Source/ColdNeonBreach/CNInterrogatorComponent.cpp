// Cold Neon: Breach - Enforcer interrogation (vertical slice build order, S3).

#include "CNInterrogatorComponent.h"
#include "CNInterrogationSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "StateAIController.h"

#define LOCTEXT_NAMESPACE "ColdNeonInterrogator"

namespace CNInterrogatorUtil
{
	constexpr int32 MaxQuestions = 3;

	/** Added to StopDistance when we check that the Enforcer has arrived. */
	constexpr float ArriveTolerance = 40.0f;

	/** The player must be on the same floor. */
	constexpr float MaxHeightDifference = 150.0f;

	/** A finished or failed walk is ordered again this often. */
	constexpr float MoveRetrySeconds = 0.5f;

	/** Longer than our tick interval, so the hold lasts until the next tick. */
	constexpr float DecayHoldSeconds = 0.3f;
}

UCNInterrogatorComponent::UCNInterrogatorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UCNInterrogatorComponent::GetQuestionRows(TArray<FCNInterrogationRow>& OutRows) const
{
	OutRows.Reset();
	for (const FDataTableRowHandle& Handle : Questions)
	{
		if (OutRows.Num() >= CNInterrogatorUtil::MaxQuestions) break;
		if (Handle.IsNull()) continue;

		// Logs a warning itself when the row does not exist.
		if (const FCNInterrogationRow* Row = Handle.GetRow<FCNInterrogationRow>(TEXT("CNInterrogator")))
		{
			OutRows.Add(*Row);
		}
	}
}

FVector UCNInterrogatorComponent::GetFaceLocation() const
{
	const AActor* Owner = GetOwner();
	if (!Owner) return FVector::ZeroVector;

	const USkeletalMeshComponent* Mesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	if (Mesh && !FaceBone.IsNone() && Mesh->DoesSocketExist(FaceBone))
	{
		return Mesh->GetSocketLocation(FaceBone);
	}

	const APawn* Pawn = Cast<APawn>(Owner);
	return Pawn ? Pawn->GetPawnViewLocation() : Owner->GetActorLocation();
}

AStateAIController* UCNInterrogatorComponent::GetAttentiveController() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	AStateAIController* AI = Pawn ? Cast<AStateAIController>(Pawn->GetController()) : nullptr;
	if (!AI || !AI->bSuspectAttention || AI->TargetPlayer != nullptr || AI->IsPawnIncapacitated()) return nullptr;
	return AI;
}

void UCNInterrogatorComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AStateAIController* AI = GetAttentiveController();
	if (AI && AI->bInterrogating) return;

	UCNSuspicionComponent* Suspicion = AI ? AI->WatchedSuspicion.Get() : nullptr;
	APawn* Suspect = Suspicion ? Cast<APawn>(Suspicion->GetOwner()) : nullptr;
	UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this);

	// Calm again, out of sight, chasing, stunned, or somebody else is asking: no walk.
	if (!Suspect || Questions.Num() == 0 || !Interrogation || !Interrogation->CanStart(Suspect))
	{
		StopApproach();
		return;
	}

	const FVector ToSuspect = Suspect->GetActorLocation() - AI->GetPawn()->GetActorLocation();
	const bool bArrived = ToSuspect.Size2D() <= StopDistance + CNInterrogatorUtil::ArriveTolerance
		&& FMath::Abs(ToSuspect.Z) <= CNInterrogatorUtil::MaxHeightDifference;

	if (bArrived && AI->LineOfSightTo(Suspect))
	{
		// The subsystem stops the walk.
		ApproachController.Reset();
		Interrogation->StartInterrogation(this, AI, Suspect);
		return;
	}

	if (!ApproachController.IsValid())
	{
		ApproachController = AI;
		TimeToNextMove = 0.0f;
		UE_LOG(LogCNAI, Log, TEXT("%s walks up to %s to ask questions"), *GetNameSafe(GetOwner()), *GetNameSafe(Suspect));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Approach", "ENFORCER APPROACHING: STAND STILL AND CALM YOUR PULSE"), ECNMessageSeverity::Warning, 3.0f);
	}

	TimeToNextMove -= DeltaTime;
	if (AI->GetMoveStatus() == EPathFollowingStatus::Idle && TimeToNextMove <= 0.0f)
	{
		TimeToNextMove = CNInterrogatorUtil::MoveRetrySeconds;
		// bStopOnOverlap false: StopDistance is measured between the centres, like bArrived.
		AI->MoveToActor(Suspect, StopDistance, false);
	}

	// Once it walks over, standing calm does not send it back. If it cannot reach the player, the meter drops as usual.
	if (AI->GetMoveStatus() == EPathFollowingStatus::Moving)
	{
		Suspicion->HoldDecay(CNInterrogatorUtil::DecayHoldSeconds);
	}
}

void UCNInterrogatorComponent::StopApproach()
{
	AStateAIController* AI = ApproachController.Get();
	ApproachController.Reset();

	// A chase, an investigation or a stun already replaced our move.
	if (AI && AI->GetPawn() && AI->TargetPlayer == nullptr && !AI->bIsInvestigating && !AI->bPatrolTreeActive && !AI->IsPawnIncapacitated())
	{
		AI->StopMovement();
	}
}

#undef LOCTEXT_NAMESPACE
