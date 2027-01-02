// Cold Neon: Breach - social stealth suspicion meter (vertical slice build order, S1, GDD 3.1-3.2).

#include "CNSuspicionComponent.h"
#include "CNWatchedVolume.h"
#include "StateAIController.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "ColdNeonSuspicion"

namespace CNSuspicionUtil
{
	/** The meter is broadcast when it moved at least this much (or the level changed). */
	constexpr float BroadcastStep = 0.5f;

	/** Debug draw lifetime: a little longer than the tick interval, so lines do not flicker. */
	constexpr float DebugDrawLifetime = 0.06f;

	/** One heard step counts this long: a little longer than UBiometricsComponent::SprintNoiseInterval. */
	constexpr float HeardRunSeconds = 0.5f;

	/** Several Enforcers hear the same shot, and shots come in bursts: one HUD line for all of them. */
	constexpr double ShotMessageInterval = 5.0;

	/** Set by CN.Suspicion.Debug; forces bDrawDebug on every suspicion component. */
	static bool bForceSuspicionDebug = false;

	const TCHAR* SuspicionLevelName(ECNSuspicionLevel InLevel)
	{
		switch (InLevel)
		{
		case ECNSuspicionLevel::Suspicious: return TEXT("Suspicious");
		case ECNSuspicionLevel::Alert:      return TEXT("Alert");
		default:                            return TEXT("Calm");
		}
	}

	UCNSuspicionComponent* PlayerSuspicionFromWorld(UWorld* World)
	{
		const APawn* Pawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
		return UCNSuspicionComponent::FindOn(Pawn);
	}

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdSuspicionSet(
		TEXT("CN.Suspicion.Set"),
		TEXT("Sets the player's suspicion meter (0-100): CN.Suspicion.Set 60"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNSuspicionComponent* PlayerSuspicion = PlayerSuspicionFromWorld(World);
			if (!PlayerSuspicion)
			{
				UE_LOG(LogCNAI, Warning, TEXT("CN.Suspicion.Set: the player pawn has no CNSuspicionComponent"));
				return;
			}
			if (Args.Num() == 0) return;
			PlayerSuspicion->SetSuspicion(FCString::Atof(*Args[0]));
		}));

	static FAutoConsoleCommandWithWorld CmdSuspicionDebug(
		TEXT("CN.Suspicion.Debug"),
		TEXT("Toggles the suspicion debug view (meter, level, watcher lines)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			bForceSuspicionDebug = !bForceSuspicionDebug;
			UE_LOG(LogCNAI, Display, TEXT("Suspicion debug %s"), bForceSuspicionDebug ? TEXT("on") : TEXT("off"));
		}));
#endif
}

UCNSuspicionComponent::UCNSuspicionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.05f;
}

UCNSuspicionComponent* UCNSuspicionComponent::FindOn(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UCNSuspicionComponent>() : nullptr;
}

void UCNSuspicionComponent::BeginPlay()
{
	Super::BeginPlay();

	if (const UTacticalComponent* Tactical = GetOwner() ? GetOwner()->FindComponentByClass<UTacticalComponent>() : nullptr)
	{
		LastAmmo = Tactical->CurrentAmmo;
	}

	UpdateWatchedState();
	ApplySuspicion(0.0f, true);
}

void UCNSuspicionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Let the Enforcers forget us (they keep a weak pointer, this only clears their attention).
	TArray<TWeakObjectPtr<AStateAIController>> OldWatchers = Watchers;
	Watchers.Reset();
	for (const TWeakObjectPtr<AStateAIController>& Watcher : OldWatchers)
	{
		if (AStateAIController* AI = Watcher.Get())
		{
			AI->StopWatchingSuspect(false);
		}
	}

	Super::EndPlay(EndPlayReason);
}

// -------------------------------------------------------------------------------------------------
// API
// -------------------------------------------------------------------------------------------------

void UCNSuspicionComponent::SetGazeDown(bool bNewGazeDown)
{
	if (bGazeDown == bNewGazeDown) return;
	bGazeDown = bNewGazeDown;
	OnGazeDownChanged.Broadcast(bGazeDown);
}

int32 UCNSuspicionComponent::GetWatcherCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AStateAIController>& Watcher : Watchers)
	{
		if (Watcher.IsValid()) ++Count;
	}
	return Count;
}

void UCNSuspicionComponent::AddSuspicion(float Amount)
{
	if (bFrozen || FMath::IsNearlyZero(Amount)) return;
	if (Amount > 0.0f) TimeSinceGain = 0.0f;
	ApplySuspicion(Suspicion + Amount);
}

void UCNSuspicionComponent::SetSuspicion(float NewSuspicion)
{
	TimeSinceGain = 0.0f;
	ApplySuspicion(NewSuspicion, true);
}

void UCNSuspicionComponent::SetFrozen(bool bNewFrozen)
{
	bFrozen = bNewFrozen;
	TimeSinceGain = 0.0f;
}

void UCNSuspicionComponent::ReportGunshotHeard()
{
	if (bFrozen) return;

	HoldDecay(GunshotAlertSeconds);

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastShotMessageTime >= CNSuspicionUtil::ShotMessageInterval)
	{
		LastShotMessageTime = Now;
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("ShotHeard", "SHOT HEARD: ENFORCERS ARE COMING"), ECNMessageSeverity::Alert, 3.0f);
	}

	RaiseAlert(TEXT("shot heard"));
}

void UCNSuspicionComponent::ReportRunningHeard()
{
	HeardRunLeft = CNSuspicionUtil::HeardRunSeconds;
}

void UCNSuspicionComponent::AddWatcher(AStateAIController* Watcher)
{
	if (!Watcher) return;
	const TWeakObjectPtr<AStateAIController> WatcherPtr(Watcher);
	if (!Watchers.Contains(WatcherPtr))
	{
		Watchers.Add(WatcherPtr);
		UE_LOG(LogCNAI, Verbose, TEXT("Suspicion: %s is watching (%d watcher(s))"), *GetNameSafe(Watcher->GetPawn()), GetWatcherCount());
	}

	// A late watcher joins the current mood: stare if we are already suspicious.
	if (Level != ECNSuspicionLevel::Calm)
	{
		Watcher->SetSuspectAttention(true);
	}
}

void UCNSuspicionComponent::RemoveWatcher(AStateAIController* Watcher)
{
	Watchers.Remove(TWeakObjectPtr<AStateAIController>(Watcher));
}

// -------------------------------------------------------------------------------------------------
// Tick
// -------------------------------------------------------------------------------------------------

void UCNSuspicionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	PruneWatchers();
	if (bFrozen) return;

	UpdateWatchedState();
	DecayHoldLeft = FMath::Max(0.0f, DecayHoldLeft - DeltaTime);
	HeardRunLeft = FMath::Max(0.0f, HeardRunLeft - DeltaTime);

	const UBiometricsComponent* Bio = GetOwner()->FindComponentByClass<UBiometricsComponent>();
	const bool bOutOfPlay = Bio && Bio->bHasPassedOut;

	TArray<AStateAIController*> Seeing;
	if (bWatched && !bOutOfPlay)
	{
		GetSeeingWatchers(Seeing);
	}

	float GainPerSecond = 0.0f;
	if (Seeing.Num() > 0)
	{
		if (IsUsingWeaponInView(Seeing))
		{
			RaiseAlert(TEXT("stun gun drawn in view"));
		}
		else
		{
			GainPerSecond = ComputeGainPerSecond(Seeing);
		}
	}
	else if (const UTacticalComponent* Tactical = GetOwner()->FindComponentByClass<UTacticalComponent>())
	{
		// Shots nobody saw must not count later.
		LastAmmo = Tactical->CurrentAmmo;
	}

	if (bWatched && !bOutOfPlay && HeardRunLeft > 0.0f)
	{
		GainPerSecond = FMath::Max(GainPerSecond, HeardRunGainPerSecond);
	}

	if (GainPerSecond > 0.0f)
	{
		TimeSinceGain = 0.0f;
		ApplySuspicion(Suspicion + GainPerSecond * DeltaTime);
	}
	else
	{
		TimeSinceGain += DeltaTime;

		// The meter stays full while an Enforcer is still chasing you or searching for you.
		const bool bHoldAlert = (Level == ECNSuspicionLevel::Alert) && IsAnyoneAfterOwner();
		if (!bHoldAlert && DecayHoldLeft <= 0.0f && TimeSinceGain >= DecayDelay && Suspicion > 0.0f)
		{
			const float Rate = DecayPerSecond * (bGazeDown ? GazeDownDecayMultiplier : 1.0f);
			ApplySuspicion(Suspicion - Rate * DeltaTime);
		}
	}

	if (bDrawDebug || CNSuspicionUtil::bForceSuspicionDebug)
	{
		DrawDebug(Seeing, GainPerSecond);
	}
}

void UCNSuspicionComponent::PruneWatchers()
{
	Watchers.RemoveAll([](const TWeakObjectPtr<AStateAIController>& Watcher)
	{
		const AStateAIController* AI = Watcher.Get();
		return !AI || !AI->GetPawn() || AI->IsPawnIncapacitated();
	});
}

void UCNSuspicionComponent::UpdateWatchedState()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	TArray<AActor*> Volumes;
	Owner->GetOverlappingActors(Volumes, ACNWatchedVolume::StaticClass());

	ACNWatchedVolume* NewVolume = nullptr;
	for (AActor* Actor : Volumes)
	{
		ACNWatchedVolume* Volume = Cast<ACNWatchedVolume>(Actor);
		if (!Volume) continue;
		// Prefer a volume with crowd flow, so the cadence rule works where boxes overlap.
		if (!NewVolume || (Volume->bHasCrowdFlow && !NewVolume->bHasCrowdFlow))
		{
			NewVolume = Volume;
		}
	}
	ActiveVolume = NewVolume;

	const bool bNowWatched = (NewVolume != nullptr);
	if (bNowWatched == bWatched) return;

	bWatched = bNowWatched;
	UE_LOG(LogCNAI, Log, TEXT("Suspicion: %s Watched area %s"), bWatched ? TEXT("entered") : TEXT("left"),
		NewVolume ? *NewVolume->ZoneName.ToString() : TEXT("-"));
	OnWatchedChanged.Broadcast(bWatched);

	if (!bWatched)
	{
		// Stepping out of the public space in front of an Enforcer: restricted area, the old rule applies.
		TArray<TWeakObjectPtr<AStateAIController>> OldWatchers = Watchers;
		Watchers.Reset();
		for (const TWeakObjectPtr<AStateAIController>& Watcher : OldWatchers)
		{
			AStateAIController* AI = Watcher.Get();
			if (!AI) continue;

			if (AI->LineOfSightTo(Owner))
			{
				UE_LOG(LogCNAI, Log, TEXT("Suspicion: %s saw you leave the Watched area, engaging"), *GetNameSafe(AI->GetPawn()));
				AI->EngageFromSuspicion(Owner);
			}
			else
			{
				AI->StopWatchingSuspect(true);
			}
		}
	}
}

void UCNSuspicionComponent::GetSeeingWatchers(TArray<AStateAIController*>& OutSeeing) const
{
	const AActor* Owner = GetOwner();
	for (const TWeakObjectPtr<AStateAIController>& Watcher : Watchers)
	{
		AStateAIController* AI = Watcher.Get();
		if (AI && AI->LineOfSightTo(Owner))
		{
			OutSeeing.Add(AI);
		}
	}
}

float UCNSuspicionComponent::ComputeGainPerSecond(const TArray<AStateAIController*>& Seeing) const
{
	const AActor* Owner = GetOwner();
	const UBiometricsComponent* Bio = Owner->FindComponentByClass<UBiometricsComponent>();
	if (Bio && Bio->bIsHiding) return 0.0f;

	float Gain = 0.0f;

	// Cadence: running.
	const FVector Velocity = Owner->GetVelocity();
	const float Speed = static_cast<float>(Velocity.Size2D());
	const float RunSpeed = Bio ? Bio->SprintSpeedThreshold : 450.0f;
	if (Speed >= RunSpeed)
	{
		Gain += RunGainPerSecond;
	}

	// Cadence: against the crowd.
	const ACNWatchedVolume* Volume = ActiveVolume.Get();
	if (Volume && Volume->bHasCrowdFlow && Speed >= FlowMinSpeed)
	{
		const float FlowDot = static_cast<float>(FVector::DotProduct(Velocity.GetSafeNormal2D(), Volume->GetFlowDirection()));
		if (FlowDot <= AgainstFlowDot)
		{
			Gain += AgainstFlowGainPerSecond;
		}
	}

	// Gaze at faces, and the biometric visor at close range.
	FVector ViewLocation = Owner->GetActorLocation();
	FRotator ViewRotation = Owner->GetActorRotation();
	if (const APawn* OwnerPawn = Cast<APawn>(Owner))
	{
		if (const AController* OwnerController = OwnerPawn->GetController())
		{
			OwnerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
		}
	}
	const FVector ViewDir = ViewRotation.Vector();
	const float GazeCos = FMath::Cos(FMath::DegreesToRadians(GazeHalfAngleDegrees));

	bool bGazing = false;
	float ClosestDist = TNumericLimits<float>::Max();
	for (const AStateAIController* AI : Seeing)
	{
		const APawn* WatcherPawn = AI->GetPawn();
		if (!WatcherPawn) continue;

		const float WatcherDist = static_cast<float>(FVector::Dist(Owner->GetActorLocation(), WatcherPawn->GetActorLocation()));
		ClosestDist = FMath::Min(ClosestDist, WatcherDist);

		if (!bGazeDown && !bGazing)
		{
			const FVector ToFace = WatcherPawn->GetPawnViewLocation() - ViewLocation;
			const float FaceDist = static_cast<float>(ToFace.Size());
			if (FaceDist <= GazeRange && FaceDist > KINDA_SMALL_NUMBER
				&& FVector::DotProduct(ViewDir, ToFace / FaceDist) >= GazeCos)
			{
				bGazing = true;
			}
		}
	}
	if (bGazing)
	{
		Gain += GazeGainPerSecond;
	}

	if (Bio && ClosestDist <= VisorRange && Bio->CurrentBPM > VisorBPMThreshold)
	{
		Gain += (Bio->CurrentBPM - VisorBPMThreshold) * VisorGainPerBPM;
	}

	if (Bio && Bio->bIsHacking)
	{
		Gain += HackingGainPerSecond;
	}

	return Gain;
}

bool UCNSuspicionComponent::IsUsingWeaponInView(const TArray<AStateAIController*>& Seeing)
{
	const UTacticalComponent* Tactical = GetOwner()->FindComponentByClass<UTacticalComponent>();
	if (!Tactical) return false;

	const bool bFired = (LastAmmo != INDEX_NONE) && (Tactical->CurrentAmmo < LastAmmo);
	LastAmmo = Tactical->CurrentAmmo;

	return bWeaponInstantAlert && Seeing.Num() > 0 && (Tactical->bIsAiming || bFired);
}

bool UCNSuspicionComponent::IsAnyoneAfterOwner() const
{
	const AActor* Owner = GetOwner();
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		if (It->IsPawnIncapacitated()) continue;

		const bool bSearchesOwner = It->EnemyArchetype == EEnemyArchetype::HumanEnforcer && It->IsHuntingPlayer();
		if (It->TargetPlayer == Owner || bSearchesOwner)
		{
			return true;
		}
	}
	return false;
}

// -------------------------------------------------------------------------------------------------
// Meter and levels
// -------------------------------------------------------------------------------------------------

void UCNSuspicionComponent::ApplySuspicion(float NewSuspicion, bool bForceBroadcast)
{
	NewSuspicion = FMath::Clamp(NewSuspicion, 0.0f, 100.0f);
	const ECNSuspicionLevel OldLevel = Level;

	Suspicion = NewSuspicion;
	UpdateLevel();

	const bool bMoved = FMath::Abs(Suspicion - LastBroadcastSuspicion) >= CNSuspicionUtil::BroadcastStep
		|| (Suspicion <= 0.0f && LastBroadcastSuspicion > 0.0f)
		|| (Suspicion >= 100.0f && LastBroadcastSuspicion < 100.0f);

	// RaiseAlert already broadcast the jump to Alert.
	const bool bJustAlerted = (Level == ECNSuspicionLevel::Alert && OldLevel != ECNSuspicionLevel::Alert);
	if (!bJustAlerted && (bForceBroadcast || bMoved || OldLevel != Level))
	{
		LastBroadcastSuspicion = Suspicion;
		OnSuspicionChanged.Broadcast(Suspicion, Level);
	}
}

void UCNSuspicionComponent::UpdateLevel()
{
	switch (Level)
	{
	case ECNSuspicionLevel::Calm:
		if (Suspicion >= 100.0f)                    RaiseAlert(TEXT("meter full"));
		else if (Suspicion >= SuspiciousThreshold)  SetLevel(ECNSuspicionLevel::Suspicious);
		break;

	case ECNSuspicionLevel::Suspicious:
		if (Suspicion >= 100.0f)                    RaiseAlert(TEXT("meter full"));
		else if (Suspicion < CalmThreshold)         SetLevel(ECNSuspicionLevel::Calm);
		break;

	case ECNSuspicionLevel::Alert:
		if (Suspicion < AlertResetThreshold)
		{
			SetLevel(Suspicion < CalmThreshold ? ECNSuspicionLevel::Calm : ECNSuspicionLevel::Suspicious);
		}
		break;
	}
}

void UCNSuspicionComponent::SetLevel(ECNSuspicionLevel NewLevel)
{
	if (Level == NewLevel) return;

	const ECNSuspicionLevel OldLevel = Level;
	Level = NewLevel;
	UE_LOG(LogCNAI, Log, TEXT("Suspicion: %s -> %s (%.0f)"),
		CNSuspicionUtil::SuspicionLevelName(OldLevel), CNSuspicionUtil::SuspicionLevelName(NewLevel), Suspicion);

	if (NewLevel == ECNSuspicionLevel::Suspicious && OldLevel == ECNSuspicionLevel::Calm)
	{
		const bool bOnlyHeard = HeardRunLeft > 0.0f && GetWatcherCount() == 0;
		UCNMessageSubsystem::SendHUD(this, bOnlyHeard
			? LOCTEXT("SuspiciousHeard", "SUSPICION: AN ENFORCER HEARS YOU RUNNING")
			: LOCTEXT("Suspicious", "SUSPICION: AN ENFORCER IS WATCHING YOU"), ECNMessageSeverity::Warning, 2.5f);
	}

	// Watchers stare while we are suspicious, and go back to their patrol once we are calm again.
	if (NewLevel != ECNSuspicionLevel::Alert)
	{
		const bool bAttend = (NewLevel == ECNSuspicionLevel::Suspicious);
		TArray<TWeakObjectPtr<AStateAIController>> Current = Watchers;
		for (const TWeakObjectPtr<AStateAIController>& Watcher : Current)
		{
			if (AStateAIController* AI = Watcher.Get())
			{
				AI->SetSuspectAttention(bAttend);
			}
		}
	}
}

void UCNSuspicionComponent::RaiseAlert(const TCHAR* Reason)
{
	TimeSinceGain = 0.0f;
	const bool bWasAlert = (Level == ECNSuspicionLevel::Alert);

	Suspicion = 100.0f;
	Level = ECNSuspicionLevel::Alert;
	if (!bWasAlert || LastBroadcastSuspicion < 100.0f)
	{
		LastBroadcastSuspicion = Suspicion;
		OnSuspicionChanged.Broadcast(Suspicion, Level);
	}

	// Every Enforcer that sees you right now engages; they also call their allies.
	TArray<AStateAIController*> Seeing;
	GetSeeingWatchers(Seeing);
	if (Seeing.Num() > 0 || !bWasAlert)
	{
		UE_LOG(LogCNAI, Log, TEXT("Suspicion: ALERT (%s), %d Enforcer(s) engage"), Reason, Seeing.Num());
	}

	AActor* Owner = GetOwner();
	for (AStateAIController* AI : Seeing)
	{
		AI->EngageFromSuspicion(Owner);
	}
}

// -------------------------------------------------------------------------------------------------
// Debug
// -------------------------------------------------------------------------------------------------

void UCNSuspicionComponent::DrawDebug(const TArray<AStateAIController*>& Seeing, float GainPerSecond) const
{
#if ENABLE_DRAW_DEBUG
	const AActor* Owner = GetOwner();
	if (!Owner || !GetWorld()) return;

	const FColor LevelColor = (Level == ECNSuspicionLevel::Alert) ? FColor::Red
		: (Level == ECNSuspicionLevel::Suspicious ? FColor::Orange : FColor::Green);

	for (const TWeakObjectPtr<AStateAIController>& Watcher : Watchers)
	{
		const AStateAIController* AI = Watcher.Get();
		const APawn* WatcherPawn = AI ? AI->GetPawn() : nullptr;
		if (!WatcherPawn) continue;

		const bool bSees = Seeing.Contains(AI);
		DrawDebugLine(GetWorld(), WatcherPawn->GetPawnViewLocation(), Owner->GetActorLocation() + FVector(0, 0, 60),
			bSees ? LevelColor : FColor(90, 90, 90), false, CNSuspicionUtil::DebugDrawLifetime, 0, 1.5f);
	}

	const FString Text = FString::Printf(TEXT("SUSPICION %.0f  %s  %s  +%.1f/s  watchers %d%s"),
		Suspicion, CNSuspicionUtil::SuspicionLevelName(Level), bWatched ? TEXT("WATCHED") : TEXT("ALONE"),
		GainPerSecond, GetWatcherCount(), bGazeDown ? TEXT("  GAZE DOWN") : TEXT(""));
	DrawDebugString(GetWorld(), FVector(0, 0, 120), Text, const_cast<AActor*>(Owner), LevelColor, CNSuspicionUtil::DebugDrawLifetime, true, 1.2f);
#endif
}

#undef LOCTEXT_NAMESPACE
