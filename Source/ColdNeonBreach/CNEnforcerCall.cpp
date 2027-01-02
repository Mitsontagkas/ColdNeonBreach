// Cold Neon: Breach - alarm of the Zone A checks (A2 scanner, laser lattice): an Enforcer walks over and asks.

#include "CNEnforcerCall.h"
#include "BiometricsComponent.h"
#include "CNInterrogationSubsystem.h"
#include "CNInterrogatorComponent.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "StateAIController.h"

namespace CNEnforcerCallUtil
{
	/** Enforcers of the zones below do not hear the alarm. */
	constexpr double MaxHeight = 500.0;

	/** How often we check that the Enforcer is still on his way. */
	constexpr float CheckSeconds = 1.0f;

	/** Longer than a frame, so the suspicion meter does not drop while nobody holds the player. */
	constexpr float DecayHoldSeconds = 0.3f;
}

APawn* FCNEnforcerCall::Start(const AActor& Caller, APawn* InPlayer, float AlarmSuspicion, float InRadius)
{
	Stop();

	Player = InPlayer;
	Suspicion = UCNSuspicionComponent::FindOn(InPlayer);
	Radius = InRadius;
	Responder.Reset();
	if (!InPlayer) return nullptr;

	if (UCNSuspicionComponent* Meter = Suspicion.Get())
	{
		Meter->SetSuspicion(FMath::Max(Meter->GetSuspicion(), AlarmSuspicion));
	}

	SendResponder(Caller);
	AStateAIController* AI = Responder.Get();
	if (!AI)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: no Enforcer with Questions within %.0f cm"), *Caller.GetName(), Radius);
		return nullptr;
	}

	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(&Caller)) Interrogation->EndCooldown();
	Hold();
	return AI->GetPawn();
}

bool FCNEnforcerCall::Tick(const AActor& Caller, float DeltaTime)
{
	const UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(&Caller);
	if (Interrogation && Interrogation->IsActive())
	{
		Release(true);
		return true;
	}

	const APawn* Pawn = Player.Get();
	const UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
	if (!Bio || Bio->bHasPassedOut || Bio->bIsInDangerZone)
	{
		// Dead, or an enemy is already on them: do not hold them in place for the arrest.
		Release(false);
		return false;
	}

	if (!bHolding)
	{
		if (UCNSuspicionComponent* Meter = Suspicion.Get()) Meter->HoldDecay(CNEnforcerCallUtil::DecayHoldSeconds);
	}

	TimeToCheck -= DeltaTime;
	if (TimeToCheck <= 0.0f)
	{
		SendResponder(Caller);
		// Stunned on the way, and there is nobody else.
		if (!Responder.IsValid()) Release(false);
	}
	return false;
}

void FCNEnforcerCall::Stop()
{
	Release(false);
}

// -------------------------------------------------------------------------------------------------
// Enforcer
// -------------------------------------------------------------------------------------------------

AStateAIController* FCNEnforcerCall::FindResponder(const AActor& Caller) const
{
	const APawn* Pawn = Player.Get();
	if (!Pawn) return nullptr;

	AStateAIController* Nearest = nullptr;
	double NearestDist = Radius;
	for (TActorIterator<AStateAIController> It(Caller.GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;

		// The standing guards only stare, so calling them would leave the player waiting.
		const UCNInterrogatorComponent* Interrogator = EnemyPawn->FindComponentByClass<UCNInterrogatorComponent>();
		if (!Interrogator || Interrogator->Questions.Num() == 0) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - Pawn->GetActorLocation();
		if (FMath::Abs(ToEnemy.Z) > CNEnforcerCallUtil::MaxHeight || ToEnemy.Size2D() > NearestDist) continue;

		NearestDist = ToEnemy.Size2D();
		Nearest = *It;
	}
	return Nearest;
}

void FCNEnforcerCall::SendResponder(const AActor& Caller)
{
	TimeToCheck = CNEnforcerCallUtil::CheckSeconds;

	AStateAIController* AI = Responder.Get();
	const bool bFirstCall = AI == nullptr;
	if (!AI || !AI->GetPawn() || AI->IsPawnIncapacitated())
	{
		AI = FindResponder(Caller);
		Responder = AI;
	}

	APawn* Pawn = Player.Get();
	// Hunting, or already walking up to the player.
	if (!AI || !Pawn || AI->TargetPlayer != nullptr || AI->bSuspectAttention) return;

	UCNSuspicionComponent* Meter = Suspicion.Get();
	// Perception reports only changes: an Enforcer that already sees the player must not walk off to "investigate".
	const bool bSeesPlayer = AI->AIPerceptionComp
		&& AI->AIPerceptionComp->HasActiveStimulus(*Pawn, UAISense::GetSenseID<UAISense_Sight>());
	if (bSeesPlayer && Meter && Meter->IsWatched())
	{
		AI->BeginWatchingSuspect(Meter);
	}
	else if (bFirstCall || !AI->bIsInvestigating || AI->IsSearching())
	{
		// He sees the player on the way, and the suspicion meter makes him stop and ask.
		FVector Goal = Pawn->GetActorLocation();
		AI->FindSpotNextTo(Goal, Goal);
		AI->ReceiveAllyAlert(Pawn, Goal);
	}
}

bool FCNEnforcerCall::IsEnforcerNear(const AActor& Caller, const FVector& Location, double Reach)
{
	for (TActorIterator<AStateAIController> It(Caller.GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->bInterrogating) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - Location;
		if (ToEnemy.Size2D() <= Reach && FMath::Abs(ToEnemy.Z) <= CNEnforcerCallUtil::MaxHeight) return true;
	}
	return false;
}

// -------------------------------------------------------------------------------------------------
// Hold
// -------------------------------------------------------------------------------------------------

void FCNEnforcerCall::Hold()
{
	const APawn* Pawn = Player.Get();
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
	if (bHolding || !PC || !Bio || Bio->bHasPassedOut || Bio->bIsInDangerZone) return;

	// The same lock as an Enforcer's question, so cameras, weapons and Interact already respect it.
	bHolding = true;
	Bio->bIsInterrogated = true;
	PC->SetIgnoreMoveInput(true);
	if (UCNSuspicionComponent* Meter = Suspicion.Get()) Meter->SetFrozen(true);
}

void FCNEnforcerCall::Release(bool bHandOver)
{
	if (!bHolding) return;
	bHolding = false;

	const APawn* Pawn = Player.Get();
	// A counter: the interrogation added its own.
	if (APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr) PC->SetIgnoreMoveInput(false);
	if (bHandOver) return;

	if (UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr) Bio->bIsInterrogated = false;
	if (UCNSuspicionComponent* Meter = Suspicion.Get()) Meter->SetFrozen(false);
}
