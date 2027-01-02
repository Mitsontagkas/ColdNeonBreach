// Cold Neon: Breach - Enforcer interrogation (vertical slice build order, S3).

#include "CNInterrogatorComponent.h"
#include "CNInterrogationSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "Sound/SoundBase.h"
#include "StateAIController.h"

#define LOCTEXT_NAMESPACE "ColdNeonInterrogator"

namespace CNInterrogatorUtil
{
	constexpr int32 MaxQuestions = 3;

	/** Added to StopDistance when we check that the Enforcer has arrived. */
	constexpr float ArriveTolerance = 40.0f;

	/** The player must be on the same floor. */
	constexpr float MaxHeightDifference = 150.0f;

	/**
	 * The walk itself goes closer than StopDistance: bArrived ends it. Path following adds the radius of the player and
	 * measures from the end of the path, so a walk that ends near StopDistance can stop just outside of bArrived for good.
	 * It also brings the Enforcer around a corner that hides the player.
	 */
	constexpr float WalkAcceptance = 50.0f;

	/** The same for a player in a passage that is too narrow for the Enforcer: he walks up to its entrance. */
	constexpr float SpotAcceptance = 10.0f;

	/** An Enforcer that is still not asking writes the reason to the log this often. */
	constexpr float WaitLogSeconds = 5.0f;

	/** A finished or failed walk is ordered again this often. */
	constexpr float MoveRetrySeconds = 0.5f;

	/** Longer than our tick interval, so the hold lasts until the next tick. */
	constexpr float DecayHoldSeconds = 0.3f;
}

void FCNInterrogationRow::GetShuffledAnswers(TArray<FText>& OutTexts, TArray<TObjectPtr<USoundBase>>& OutVoices, int32& OutCorrect) const
{
	struct FShownAnswer
	{
		FText Text;
		USoundBase* Voice = nullptr;
		bool bCorrect = false;
	};
	TArray<FShownAnswer> Shown;
	const FText* RowAnswers[] = { &Answer1, &Answer2, &Answer3 };
	USoundBase* const RowVoices[] = { Voice1.Get(), Voice2.Get(), Voice3.Get() };
	const int32 CorrectNumber = FMath::Clamp(CorrectAnswer, 1, 3);
	for (int32 i = 0; i < 3; ++i)
	{
		if (RowAnswers[i]->IsEmpty()) continue;
		FShownAnswer& Entry = Shown.AddDefaulted_GetRef();
		Entry.Text = *RowAnswers[i];
		Entry.Voice = RowVoices[i];
		Entry.bCorrect = (i + 1 == CorrectNumber);
	}
	for (int32 i = Shown.Num() - 1; i > 0; --i)
	{
		Shown.Swap(i, FMath::RandRange(0, i));
	}

	OutTexts.Reset();
	OutVoices.Reset();
	OutCorrect = 0;
	for (int32 i = 0; i < 3; ++i)
	{
		const bool bExists = Shown.IsValidIndex(i);
		OutTexts.Add(bExists ? Shown[i].Text : FText::GetEmpty());
		OutVoices.Add(bExists ? Shown[i].Voice : nullptr);
		if (bExists && Shown[i].bCorrect) OutCorrect = i + 1;
	}
	if (OutCorrect == 0)
	{
		UE_LOG(LogCNAI, Warning, TEXT("Interrogation: question '%s' points to an empty answer, nobody can pass it"), *Question.ToString());
	}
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

	const bool bCanSee = AI->LineOfSightTo(Suspect);
	if (bArrived && bCanSee)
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
		TimeToWaitLog = CNInterrogatorUtil::WaitLogSeconds;
		UE_LOG(LogCNAI, Log, TEXT("%s walks up to %s to ask questions"), *GetNameSafe(GetOwner()), *GetNameSafe(Suspect));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Approach", "ENFORCER APPROACHING: STAND STILL AND CALM YOUR PULSE"), ECNMessageSeverity::Warning, 3.0f);
	}

	TimeToNextMove -= DeltaTime;
	if (AI->GetMoveStatus() == EPathFollowingStatus::Idle && TimeToNextMove <= 0.0f)
	{
		TimeToNextMove = CNInterrogatorUtil::MoveRetrySeconds;
		FVector Spot;
		if (AI->FindSpotNextTo(Suspect->GetActorLocation(), Spot))
		{
			AI->MoveToLocation(Spot, CNInterrogatorUtil::SpotAcceptance, false);
		}
		else
		{
			AI->MoveToActor(Suspect, CNInterrogatorUtil::WalkAcceptance, false);
		}
	}

	TimeToWaitLog -= DeltaTime;
	if (TimeToWaitLog <= 0.0f)
	{
		TimeToWaitLog = CNInterrogatorUtil::WaitLogSeconds;
		UE_LOG(LogCNAI, Log, TEXT("%s is still on the way: %.0f cm from the player (asks at %.0f), height %.0f, sees them %d, walking %d"),
			*GetNameSafe(GetOwner()), ToSuspect.Size2D(), StopDistance + CNInterrogatorUtil::ArriveTolerance, ToSuspect.Z,
			bCanSee ? 1 : 0, AI->GetMoveStatus() == EPathFollowingStatus::Moving ? 1 : 0);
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
