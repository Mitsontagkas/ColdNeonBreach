// Fill out your copyright notice in the Description page of Project Settings.
#include "StateAIController.h"
#include "BiometricsComponent.h"
#include "HealthComponent.h"
#include "TacticalComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "NavigationSystem.h"
#include "BrainComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "CNCheckpointSubsystem.h"
#include "CNSuspicionComponent.h"
#include "CNPatrolComponent.h"
#include "CNPatrolRoute.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonAI"

namespace CNBrainKeys
{
	static const FName TargetActor(TEXT("TargetActor"));
	static const FName SearchLocation(TEXT("SearchLocation"));
}

namespace CNHearingUtil
{
	/** A noise this close to the place he already walks to changes nothing. */
	constexpr float SameSpotRadius = 300.0f;

	/** While the player keeps running, the walking goal follows at this pace (s). */
	constexpr double StepMoveInterval = 1.0;

	/** Steps are not heard through a floor (cm). */
	constexpr double MaxStepHeight = 250.0;
}

namespace CNSearchUtil
{
	/** Random points to choose from. */
	constexpr int32 NumCandidates = 8;

	/** A point closer than this to the Enforcer is no search (cm). */
	constexpr double MinDistance = 300.0;

	/** Several Enforcers run to the same place and block each other: this close counts as arrived (cm). */
	constexpr double ArrivedDistance = 400.0;

	/** A shot from an area without NavMesh (the blind spot of Zone B): this far to its edge, cm. */
	constexpr double MaxEdgeDistance = 2000.0;
}

AStateAIController::AStateAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	AIPerceptionComp = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerceptionComp"));
	SetPerceptionComponent(*AIPerceptionComp);

	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 1500.0f;
	SightConfig->LoseSightRadius = 1800.0f;
	SightConfig->PeripheralVisionAngleDegrees = 75.0f;
	SightConfig->SetMaxAge(2.0f);
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	AIPerceptionComp->ConfigureSense(*SightConfig);

	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = 2000.0f;
	HearingConfig->SetMaxAge(3.0f);
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;
	AIPerceptionComp->ConfigureSense(*HearingConfig);

	AIPerceptionComp->SetDominantSense(SightConfig->GetSenseImplementation());
}

void AStateAIController::BeginPlay()
{
	Super::BeginPlay();

	if (AIPerceptionComp)
	{
		AIPerceptionComp->OnTargetPerceptionUpdated.AddDynamic(this, &AStateAIController::OnTargetDetected);
	}
}

void AStateAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (InPawn)
	{
		if (InPawn->ActorHasTag(FName("HumanEnforcer")))
		{
			EnemyArchetype = EEnemyArchetype::HumanEnforcer;
			AttackRange = 750.0f;
			AttackBPMPenalty = 20.0f;
			AttackInterval = 1.5f;
			ArrestRange = 150.0f;      // GDD: Enforcers arrest, they do not kill
			bAttackTerminates = false;
			ApplySightMetrics(1500.0f, 70.0f);  // 140 degrees in total, twice GDD 4.2: kept after the Gate 1 run [TUNE]
			ApplyHearingRange(6000.0f);         // above UTacticalComponent::GunshotNoiseRadius
		}
		else if (InPawn->ActorHasTag(FName("HeavyGoliath")))
		{
			EnemyArchetype = EEnemyArchetype::HeavyGoliath;
			AttackRange = 200.0f;      // blueprint C4: grab range (BT_Goliath uses its own value)
			AttackBPMPenalty = 40.0f;
			AttackInterval = 2.2f;
			ArrestRange = 0.0f;
			bAttackTerminates = true;  // GDD: Goliath (Unit-93) kills
			ApplySightMetrics(800.0f, 60.0f);  // blueprint C4: hunts by hearing [TUNE]

			// GDD 4.3: cannot be killed, an EMP only staggers it.
			if (UHealthComponent* GoliathHealth = InPawn->FindComponentByClass<UHealthComponent>())
			{
				GoliathHealth->bInvulnerable = true;
				GoliathHealth->MaxEMPStunSeconds = 2.0f;
			}

			if (!GetBrainTree())
			{
				UE_LOG(LogCNAI, Warning, TEXT("%s has no Brain Tree in its CN Patrol component: old FSM, no search or grab wind-up"), *GetNameSafe(InPawn));
			}
		}
		else
		{
			EnemyArchetype = EEnemyArchetype::SurveillanceDrone;
			AttackRange = 180.0f;
			AttackBPMPenalty = 25.0f;
			AttackInterval = 2.0f;
			ArrestRange = 0.0f;        // drones only shock (+BPM) and call Enforcers
			bAttackTerminates = false;
			ApplySightMetrics(2000.0f, 25.0f);  // searchlight cone, 50 degrees in total (GDD 4.1: 35) [TUNE]
		}
	}

	// Safety: react to our own pawn dying / being EMP-stunned (clears timers, danger contribution, target).
	BindToPawnHealth(InPawn);
	SetActorTickEnabled(true);

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 1.0f, false);
}

void AStateAIController::OnUnPossess()
{
	// Pawn is still valid here, so movement/focus/scanner can be stopped cleanly before Super clears it.
	ResetCombatState();
	UnbindFromPawnHealth();

	Super::OnUnPossess();
}

void AStateAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Never leave the player in the danger zone because this controller was destroyed or the level unloaded.
	ReleaseDangerContribution();
	if (UCNSuspicionComponent* Suspicion = WatchedSuspicion.Get())
	{
		Suspicion->RemoveWatcher(this);
	}
	WatchedSuspicion.Reset();
	UnbindFromPawnHealth();

	Super::EndPlay(EndPlayReason);
}

void AStateAIController::BindToPawnHealth(APawn* InPawn)
{
	UnbindFromPawnHealth();
	if (!InPawn) return;

	if (UHealthComponent* HealthComp = InPawn->FindComponentByClass<UHealthComponent>())
	{
		HealthComp->OnEntityDied.AddUniqueDynamic(this, &AStateAIController::HandlePawnDied);
		HealthComp->OnEMPStunChanged.AddUniqueDynamic(this, &AStateAIController::HandlePawnStunChanged);
		HealthComp->OnEntityDamaged.AddUniqueDynamic(this, &AStateAIController::HandlePawnDamaged);
		BoundHealthComp = HealthComp;
	}
}

void AStateAIController::UnbindFromPawnHealth()
{
	if (UHealthComponent* HealthComp = BoundHealthComp.Get())
	{
		HealthComp->OnEntityDied.RemoveDynamic(this, &AStateAIController::HandlePawnDied);
		HealthComp->OnEMPStunChanged.RemoveDynamic(this, &AStateAIController::HandlePawnStunChanged);
		HealthComp->OnEntityDamaged.RemoveDynamic(this, &AStateAIController::HandlePawnDamaged);
	}
	BoundHealthComp.Reset();
}

void AStateAIController::SetDangerContribution(UBiometricsComponent* TargetBio)
{
	if (DangerTargetBio.Get() != TargetBio)
	{
		ReleaseDangerContribution();
	}

	if (TargetBio)
	{
		// AddDangerSource is idempotent, so repeated sight events do not stack.
		TargetBio->AddDangerSource(this);
		DangerTargetBio = TargetBio;
	}
}

void AStateAIController::ReleaseDangerContribution()
{
	if (UBiometricsComponent* TargetBio = DangerTargetBio.Get())
	{
		TargetBio->RemoveDangerSource(this);
	}
	DangerTargetBio.Reset();
}

void AStateAIController::ResetCombatState()
{
	StopPatrolTree();
	StopBrainTree();
	StopWatchingSuspect(false);
	ReleaseDangerContribution();

	TargetPlayer = nullptr;
	bIsInvestigating = false;
	ClearFocus(EAIFocusPriority::Gameplay);

	// StopMovement can synchronously fire OnMoveCompleted, which may schedule a patrol timer,
	// so timers are cleared after it.
	StopMovement();
	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
	GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
	GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);

	TriggerDroneScanner(false);
}

void AStateAIController::HandlePawnDied(AActor* Killer)
{
	ResetCombatState();
	GetWorldTimerManager().ClearAllTimersForObject(this);

	// No debug cone drawn on the ragdoll.
	SetActorTickEnabled(false);
}

void AStateAIController::HandlePawnStunChanged(bool bIsStunned)
{
	if (bIsStunned)
	{
		// EMP "reboots" the unit: drop target and danger contribution while it is down.
		ResetCombatState();
		return;
	}

	if (IsPawnIncapacitated()) return; // died while stunned

	// Perception only fires on change. Forget everything so a player still in view is re-detected
	// as a fresh sight event and the normal engage path (incl. attack timer) runs again.
	if (AIPerceptionComp)
	{
		AIPerceptionComp->ForgetAll();
	}

	// Short delay: HealthComponent restores MOVE_Walking right after this broadcast.
	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 0.2f, false);
}

void AStateAIController::HandlePawnDamaged(AActor* DamageCauser)
{
	// Already chasing someone: the hit changes nothing.
	if (IsPawnIncapacitated() || !IsValid(DamageCauser) || DamageCauser == GetPawn() || TargetPlayer != nullptr) return;

	// We were watching the shooter: a full meter raises the Alert and engages every Enforcer that sees them.
	UCNSuspicionComponent* Suspicion = WatchedSuspicion.Get();
	if (Suspicion && Suspicion->GetOwner() == DamageCauser && LineOfSightTo(DamageCauser))
	{
		Suspicion->AddSuspicion(100.0f);
		EngageFromSuspicion(DamageCauser);  // no-op if the Alert already made us engage
		return;
	}

	// Shot from out of sight, possibly beyond hearing range.
	StopWatchingSuspect(false);

	const FVector ShooterLocation = DamageCauser->GetActorLocation();
	StartInvestigation(ShooterLocation, -1.0f, true);

	UE_LOG(LogCNAI, Log, TEXT("%s was hit, investigating the shot from %s"), *GetNameSafe(GetPawn()), *ShooterLocation.ToCompactString());
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("HitInvestigate", "CAUTION: ENEMY HIT, SEARCHING FOR THE SHOOTER"), ECNMessageSeverity::Warning, 3.0f);
}

void AStateAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugAI)
	{
		if (APawn* MyPawn = GetPawn())
		{
			const FVector Loc = MyPawn->GetActorLocation();
			const FVector Forward = MyPawn->GetActorForwardVector();
			const float HalfAngleRad = FMath::DegreesToRadians(VisionConeHalfAngleDegrees);

			const FColor ConeColor = (TargetPlayer != nullptr) ? FColor::Red
				: (bSuspectAttention ? FColor::Orange : (bIsInvestigating ? FColor::Yellow : FColor::Green));
			DrawDebugCone(GetWorld(), Loc, Forward, SightConfig->SightRadius, HalfAngleRad, HalfAngleRad, 12, ConeColor, false, -1.0f, 0, 1.5f);
		}
	}
#endif
}

void AStateAIController::ApplySightMetrics(float Radius, float HalfAngleDegrees)
{
	if (!SightConfig || !AIPerceptionComp) return;

	// Half-angles, like PeripheralVisionAngleDegrees: 50 means 100 degrees in total.
	SightConfig->SightRadius = Radius;
	SightConfig->LoseSightRadius = Radius + 300.0f;
	SightConfig->PeripheralVisionAngleDegrees = HalfAngleDegrees;
	VisionConeHalfAngleDegrees = HalfAngleDegrees;  // debug cone + phone map

	// Re-registers the sense with the new values (the constructor configured the defaults).
	AIPerceptionComp->ConfigureSense(*SightConfig);
}

void AStateAIController::ApplyHearingRange(float Range)
{
	if (!HearingConfig || !AIPerceptionComp) return;

	HearingConfig->HearingRange = Range;
	AIPerceptionComp->ConfigureSense(*HearingConfig);
}

bool AStateAIController::IsPawnIncapacitated() const
{
	if (const APawn* ControlledPawn = GetPawn())
	{
		if (const UHealthComponent* HealthComp = ControlledPawn->FindComponentByClass<UHealthComponent>())
		{
			return HealthComp->bIsDead || HealthComp->bIsStunned;
		}
	}
	return false;
}

bool AStateAIController::IsTargetInVisionCone(const AActor* TargetActor) const
{
	const APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn || !TargetActor) return false;

	const FVector DirectionToTarget = (TargetActor->GetActorLocation() - ControlledPawn->GetActorLocation()).GetSafeNormal();
	const FVector DroneForward = ControlledPawn->GetActorForwardVector();

	const float DotResult = FVector::DotProduct(DroneForward, DirectionToTarget);
	const float ConeThreshold = FMath::Cos(FMath::DegreesToRadians(VisionConeHalfAngleDegrees));

	return DotResult >= ConeThreshold;
}

void AStateAIController::TriggerDroneScanner(bool bEnable)
{
	const FName FuncName = bEnable ? FName("StartScanner") : FName("StopScanner");
	TriggerPawnCombatEvent(FuncName);
}

void AStateAIController::TriggerPawnCombatEvent(FName EventName)
{
	if (APawn* ControlledPawn = GetPawn())
	{
		if (UFunction* FoundFunc = ControlledPawn->FindFunction(EventName))
		{
			ControlledPawn->ProcessEvent(FoundFunc, nullptr);
		}
	}
}

void AStateAIController::BroadcastAlertToAllies(AActor* SpottedPlayer, const FVector& TargetLocation)
{
	APawn* MyPawn = GetPawn();
	if (!MyPawn || !GetWorld()) return;

	int32 AlliesAlerted = 0;

	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		AStateAIController* OtherAI = *It;
		if (OtherAI && OtherAI != this && !OtherAI->IsPawnIncapacitated())
		{
			APawn* AllyPawn = OtherAI->GetPawn();
			if (AllyPawn)
			{
				const float Distance = FVector::Dist(MyPawn->GetActorLocation(), AllyPawn->GetActorLocation());
				const bool bBothEnforcers = EnemyArchetype == EEnemyArchetype::HumanEnforcer
					&& OtherAI->EnemyArchetype == EEnemyArchetype::HumanEnforcer;
				if (Distance <= (bBothEnforcers ? EnforcerCallRadius : AlertBroadcastRadius))
				{
					OtherAI->ReceiveAllyAlert(SpottedPlayer, TargetLocation);
					AlliesAlerted++;

#if ENABLE_DRAW_DEBUG
					if (bDrawDebugAI)
					{
						DrawDebugLine(GetWorld(), MyPawn->GetActorLocation() + FVector(0, 0, 60), AllyPawn->GetActorLocation() + FVector(0, 0, 60), FColor::Magenta, false, 2.5f, 0, 2.5f);
					}
#endif
				}
			}
		}
	}

	if (AlliesAlerted > 0)
	{
		const FString Msg = FString::Printf(TEXT("TACTICAL NET: %s broadcast player position to %d nearby unit(s)"), *GetNameSafe(MyPawn), AlliesAlerted);
		UE_LOG(LogCNAI, Log, TEXT("%s"), *Msg);
		UCNMessageSubsystem::SendDebug(this, Msg, FColor::Magenta, 3.0f);
	}
}

void AStateAIController::ReceiveAllyAlert(AActor* SpottedPlayer, const FVector& TargetLocation)
{
	if (IsPawnIncapacitated() || TargetPlayer != nullptr || bInterrogating) return;

	// An ally's alarm outranks quietly watching a suspect.
	StopWatchingSuspect(false);

	StartInvestigation(TargetLocation, 100.0f, true);
}

void AStateAIController::PerformCombatAttack()
{
	if (IsPawnIncapacitated() || !IsValid(TargetPlayer))
	{
		GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
		return;
	}

	APawn* MyPawn = GetPawn();
	if (!MyPawn) return;

	UBiometricsComponent* BioComp = TargetPlayer->FindComponentByClass<UBiometricsComponent>();
	if (!BioComp)
	{
		GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
		return;
	}

	// Target temporarily untouchable: skip this attack but keep the timer running,
	// so attacks resume once the player leaves hiding. The timer is cleared when the target is lost.
	if (BioComp->bIsHiding || BioComp->bHasPassedOut)
	{
		return;
	}

	// Enforcer close enough to grab: Arrest ends the run before any more suppression fire.
	if (TryArrestTarget())
	{
		return;
	}

	const float DistToPlayer = FVector::Dist(MyPawn->GetActorLocation(), TargetPlayer->GetActorLocation());

	if (DistToPlayer <= (AttackRange + 120.0f) && LineOfSightTo(TargetPlayer))
	{
		// Goliath: a landed attack is lethal (Terminated), no BPM penalty.
		if (bAttackTerminates)
		{
			TriggerPawnCombatEvent(FName("OnPerformAttack"));

			UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
			if (Checkpoints && Checkpoints->TriggerFail(ECNFailState::Terminated, MyPawn))
			{
				GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
				UE_LOG(LogCNAI, Log, TEXT("%s landed a lethal attack on the player"), *GetNameSafe(MyPawn));
			}
			return;
		}

		BioComp->IncreaseBPM(AttackBPMPenalty);

		// Camera feedback on the victim: hit shake (Tier 1 #4).
		if (UTacticalComponent* VictimTactical = TargetPlayer->FindComponentByClass<UTacticalComponent>())
		{
			VictimTactical->TriggerHitShake();
		}

		TriggerPawnCombatEvent(FName("OnPerformAttack"));

#if ENABLE_DRAW_DEBUG
		if (bDrawDebugAI)
		{
			DrawDebugLine(GetWorld(), MyPawn->GetActorLocation() + FVector(0, 0, 50), TargetPlayer->GetActorLocation() + FVector(0, 0, 50), FColor::Red, false, 0.4f, 0, 3.0f);
		}
#endif

		FText AttackerTitle = LOCTEXT("AttackDrone", "UNIT-93 DRONE SHOCK");
		if (EnemyArchetype == EEnemyArchetype::HumanEnforcer) AttackerTitle = LOCTEXT("AttackEnforcer", "ENFORCER SUPPRESSION FIRE");
		else if (EnemyArchetype == EEnemyArchetype::HeavyGoliath) AttackerTitle = LOCTEXT("AttackGoliath", "GOLIATH HEAVY PULSE");

		UE_LOG(LogCNAI, Log, TEXT("%s hit the player (+%.0f BPM)"), *GetNameSafe(MyPawn), AttackBPMPenalty);
		UCNMessageSubsystem::SendHUD(this,
			FText::Format(LOCTEXT("PlayerHit", "{0}! +{1} BPM"), AttackerTitle, FMath::RoundToInt(AttackBPMPenalty)),
			ECNMessageSeverity::Alert, 1.5f);
	}
}

void AStateAIController::OnTargetDetected(AActor* Actor, FAIStimulus Stimulus)
{
	if (IsPawnIncapacitated() || !Actor || Actor == GetPawn()) return;

	const FAISenseID SightID = UAISense::GetSenseID<UAISense_Sight>();
	const FAISenseID HearingID = UAISense::GetSenseID<UAISense_Hearing>();

	if (Stimulus.Type == HearingID && Stimulus.WasSuccessfullySensed())
	{
		// S6: the pulse is only for the Goliath, and for it the pulse replaces the heavy breathing (GDD 3.1).
		const bool bIsGoliath = EnemyArchetype == EEnemyArchetype::HeavyGoliath;
		if (Stimulus.Tag == UBiometricsComponent::NoiseTagPulse)
		{
			if (bIsGoliath) HandlePulseHeard(Stimulus.StimulusLocation);
			return;
		}
		if (bIsGoliath && Stimulus.Tag == UBiometricsComponent::NoiseTagBreathing) return;

		const bool bIsEnforcer = EnemyArchetype == EEnemyArchetype::HumanEnforcer;
		if (Stimulus.Tag == UBiometricsComponent::NoiseTagSprint)
		{
			if (bIsEnforcer) HandleSprintHeard(Actor, Stimulus.StimulusLocation);
			return;
		}
		if (bIsEnforcer && Stimulus.Tag == UTacticalComponent::NoiseTagGunshot)
		{
			HandleGunshotHeard(Actor, Stimulus.StimulusLocation);
			return;
		}

		// Staring at a suspect in a Watched area: a noise does not pull the Enforcer away.
		if (TargetPlayer == nullptr && !bSuspectAttention)
		{
			StartInvestigation(Stimulus.StimulusLocation);

			UE_LOG(LogCNAI, Log, TEXT("%s heard noise at %s, investigating"), *GetNameSafe(GetPawn()), *Stimulus.StimulusLocation.ToCompactString());
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("NoiseHeard", "CAUTION: ENEMY HEARD A NOISE AND IS INVESTIGATING"), ECNMessageSeverity::Warning, 3.0f);
		}
		return;
	}

	// S7: sight is polled by the tree's senses service.
	if (GetBrainTree()) return;

	if (UBiometricsComponent* BioComp = Actor->FindComponentByClass<UBiometricsComponent>())
	{
		if (Stimulus.Type == SightID)
		{
			if (Stimulus.WasSuccessfullySensed())
			{
				if (BioComp->bIsHiding)
				{
					if (WatchedSuspicion.IsValid() && WatchedSuspicion->GetOwner() == Actor)
					{
						StopWatchingSuspect(true);
					}
					if (TargetPlayer == Actor)
					{
						TargetPlayer = nullptr;
						ReleaseDangerContribution();
						GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
						StopMovement();
						ResumePatrol();
					}
					return;
				}

				// Sight config already applies PeripheralVisionAngleDegrees. A second cone check here
				// dropped detections that perception never re-fired (it only reports changes).

				// S1: inside a Watched (public) area an Enforcer only watches you and fills the suspicion meter.
				// Drones and Goliath, restricted areas and an already raised Alert keep the instant reaction.
				if (EnemyArchetype == EEnemyArchetype::HumanEnforcer && TargetPlayer != Actor)
				{
					UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(Actor);
					if (Suspicion && Suspicion->IsWatched() && !Suspicion->IsAlerted())
					{
						BeginWatchingSuspect(Suspicion);
						return;
					}
				}

				EngageTarget(Actor, BioComp);
			}
			else
			{
				if (TargetPlayer != Actor && WatchedSuspicion.IsValid() && WatchedSuspicion->GetOwner() == Actor)
				{
					// S3: somebody walking between them does not end the questions.
					if (!bInterrogating) StopWatchingSuspect(true);
				}
				else if (TargetPlayer == Actor)
				{
					// Only remove this AI's own contribution; other AIs may still be engaging.
					ReleaseDangerContribution();
					TargetPlayer = nullptr;
					bIsInvestigating = true;
					InvestigateLocation = Stimulus.StimulusLocation;
					PrepareSearch(InvestigateLocation);

					ClearFocus(EAIFocusPriority::Gameplay);
					StopMovement();
					GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
					GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
					GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);

					MoveToLocation(Stimulus.StimulusLocation);

					UE_LOG(LogCNAI, Log, TEXT("%s lost sight of %s, moving to last known position"), *GetNameSafe(GetPawn()), *GetNameSafe(Actor));
					UCNMessageSubsystem::SendHUD(this, LOCTEXT("TargetLost", "EVASION: ENEMY LOST SIGHT OF YOU AND IS SEARCHING"), ECNMessageSeverity::Warning, 3.0f);
				}
			}
		}
	}
}

void AStateAIController::ResumePatrol()
{
	// Dead: stop for good. Stunned: HandlePawnStunChanged(false) restarts the patrol.
	// Staring at a suspect: SetSuspectAttention(false) restarts it.
	if (!GetPawn() || IsPawnIncapacitated() || bSuspectAttention || TargetPlayer != nullptr)
	{
		return;
	}

	bIsInvestigating = false;  // the investigation move may have failed
	ClearFocus(EAIFocusPriority::Gameplay);
	TriggerDroneScanner(false);

	if (StartBrainTree()) return;

	if (!StartPatrolTree())
	{
		MoveToRandomWaypoint();
	}
}

UBehaviorTree* AStateAIController::GetBrainTree() const
{
	const UCNPatrolComponent* Patrol = GetPawn() ? GetPawn()->FindComponentByClass<UCNPatrolComponent>() : nullptr;
	return Patrol ? Patrol->BrainTree.Get() : nullptr;
}

bool AStateAIController::StartBrainTree()
{
	UBehaviorTree* Tree = GetBrainTree();
	if (!Tree) return false;
	if (bBrainTreeActive) return true;

	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);

	// Set first: the tree may already move the pawn while it starts.
	bBrainTreeActive = true;
	if (!RunBehaviorTree(Tree))
	{
		bBrainTreeActive = false;
		return false;
	}

	const UBlackboardComponent* Board = GetBlackboardComponent();
	if (!Board || Board->GetKeyID(CNBrainKeys::TargetActor) == FBlackboard::InvalidKey
		|| Board->GetKeyID(CNBrainKeys::SearchLocation) == FBlackboard::InvalidKey)
	{
		UE_LOG(LogCNAI, Warning, TEXT("%s: the Blackboard of %s needs the keys TargetActor (Object) and SearchLocation (Vector)"),
			*GetNameSafe(GetPawn()), *GetNameSafe(Tree));
	}

	UE_LOG(LogCNAI, Log, TEXT("%s runs %s"), *GetNameSafe(GetPawn()), *GetNameSafe(Tree));
	return true;
}

void AStateAIController::StopBrainTree()
{
	if (!bBrainTreeActive) return;
	bBrainTreeActive = false;

	if (BrainComponent)
	{
		BrainComponent->StopLogic(TEXT("Pawn out of action"));
	}
	if (UBlackboardComponent* Board = GetBlackboardComponent())
	{
		Board->ClearValue(CNBrainKeys::TargetActor);
		Board->ClearValue(CNBrainKeys::SearchLocation);
	}
}

void AStateAIController::UpdateBrainTarget(AActor* Player, UBiometricsComponent* Bio)
{
	if (!bBrainTreeActive || !Player) return;

	LastTargetTime = GetWorld()->GetTimeSeconds();
	if (TargetPlayer == Player) return;

	TargetPlayer = Player;
	bIsInvestigating = false;
	SetDangerContribution(Bio);
	TriggerDroneScanner(false);
	SetFocus(Player);
	BroadcastAlertToAllies(Player, Player->GetActorLocation());

	if (UBlackboardComponent* Board = GetBlackboardComponent())
	{
		Board->ClearValue(CNBrainKeys::SearchLocation);
		Board->SetValueAsObject(CNBrainKeys::TargetActor, Player);
	}

	UE_LOG(LogCNAI, Log, TEXT("%s has the player, chasing"), *GetNameSafe(GetPawn()));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("GoliathSpotted", "UNIT-93 HAS FOUND YOU"), ECNMessageSeverity::Alert, 3.0f);
}

void AStateAIController::LoseBrainTarget()
{
	if (!bBrainTreeActive || !TargetPlayer) return;

	const UBiometricsComponent* Bio = IsValid(TargetPlayer) ? TargetPlayer->FindComponentByClass<UBiometricsComponent>() : nullptr;
	const bool bRunEnded = Bio && Bio->bHasPassedOut;
	const FVector LastKnownLocation = TargetPlayer->GetActorLocation();

	TargetPlayer = nullptr;
	ReleaseDangerContribution();
	ClearFocus(EAIFocusPriority::Gameplay);

	// SearchLocation before TargetActor, so the tree goes from the chase straight to the search.
	StartInvestigation(LastKnownLocation);
	if (UBlackboardComponent* Board = GetBlackboardComponent())
	{
		Board->ClearValue(CNBrainKeys::TargetActor);
	}

	if (!bRunEnded)
	{
		UE_LOG(LogCNAI, Log, TEXT("%s lost the player, searching"), *GetNameSafe(GetPawn()));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("GoliathLost", "UNIT-93 LOST YOU AND IS SEARCHING"), ECNMessageSeverity::Warning, 3.0f);
	}
}

void AStateAIController::FinishBrainSearch()
{
	bIsInvestigating = false;
	TriggerDroneScanner(false);
	if (UBlackboardComponent* Board = GetBlackboardComponent())
	{
		Board->ClearValue(CNBrainKeys::SearchLocation);
	}
	UE_LOG(LogCNAI, Log, TEXT("%s gave up the search, back to patrol"), *GetNameSafe(GetPawn()));
}

bool AStateAIController::IsWithinGrabReach(const AActor& Target, float Range) const
{
	const APawn* MyPawn = GetPawn();
	if (!MyPawn) return false;

	constexpr float MaxHeightDifference = 200.0f;
	const FVector Delta = Target.GetActorLocation() - MyPawn->GetActorLocation();
	return Delta.SizeSquared2D() <= FMath::Square(Range) && FMath::Abs(Delta.Z) <= MaxHeightDifference;
}

bool AStateAIController::StartPatrolTree()
{
	const UCNPatrolComponent* Patrol = GetPawn()->FindComponentByClass<UCNPatrolComponent>();
	if (!Patrol || !Patrol->HasRoute()) return false;
	if (bPatrolTreeActive) return true;

	if (!Patrol->PatrolTree)
	{
		UE_LOG(LogCNAI, Warning, TEXT("%s has route %s but no Patrol Tree in its CN Patrol component, using the random patrol"),
			*GetNameSafe(GetPawn()), *GetNameSafe(Patrol->Route.Get()));
		return false;
	}

	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
	bPatrolTreeActive = RunBehaviorTree(Patrol->PatrolTree);
	if (bPatrolTreeActive)
	{
		UE_LOG(LogCNAI, Log, TEXT("%s patrols %s (%d points)"), *GetNameSafe(GetPawn()), *GetNameSafe(Patrol->Route.Get()), Patrol->Route->GetNumPoints());
	}
	return bPatrolTreeActive;
}

void AStateAIController::StopPatrolTree()
{
	if (!bPatrolTreeActive) return;

	// Cleared first: OnMoveCompleted must treat what follows as an FSM move again.
	bPatrolTreeActive = false;
	if (BrainComponent)
	{
		BrainComponent->StopLogic(TEXT("FSM state took over"));
	}
	ClearFocus(EAIFocusPriority::Gameplay);
}

void AStateAIController::MoveToRandomWaypoint()
{
	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (NavSys)
	{
		FNavLocation ProjectedLocation;

		if (NavSys->ProjectPointToNavigation(ControlledPawn->GetActorLocation(), ProjectedLocation, FVector(1000.0f, 1000.0f, 2000.0f)))
		{
			FNavLocation RandomLocation;
			if (NavSys->GetRandomPointInNavigableRadius(ProjectedLocation.Location, PatrolRadius, RandomLocation))
			{
				EPathFollowingRequestResult::Type ReqResult = MoveToLocation(RandomLocation.Location);
				if (ReqResult == EPathFollowingRequestResult::RequestSuccessful)
				{
					GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
					return;
				}
			}
		}
	}

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 1.0f, false);
}

void AStateAIController::ChaseUpdate()
{
	if (IsPawnIncapacitated()) return;

	if (TargetPlayer != nullptr)
	{
		if (TryArrestTarget())
		{
			return;
		}

		SetFocus(TargetPlayer);
		MoveToActor(TargetPlayer, GetChaseAcceptanceRadius());
	}
}

bool AStateAIController::FindSpotNextTo(const FVector& Location, FVector& OutPoint, double MaxDistance) const
{
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSys) return false;

	// The default extent is the one MoveTo itself uses.
	const FNavAgentProperties& Agent = GetNavAgentPropertiesRef();
	FNavLocation Found;
	if (NavSys->ProjectPointToNavigation(Location, Found, INVALID_NAVEXTENT, &Agent)) return false;

	// Step by step: a query over a large box looks at a limited number of polygons and can miss the closest one.
	for (const double Reach : { 200.0, 500.0, 1000.0, 2000.0 })
	{
		if (Reach > MaxDistance) break;

		// Low enough to skip the floor below and the top of the props.
		if (NavSys->ProjectPointToNavigation(Location, Found, FVector(Reach, Reach, 150.0), &Agent))
		{
			OutPoint = Found.Location;
			return true;
		}
	}
	return false;
}

float AStateAIController::GetChaseAcceptanceRadius() const
{
	return ArrestRange > 0.0f ? FMath::Max(60.0f, ArrestRange - 50.0f) : FMath::Max(80.0f, AttackRange - 50.0f);
}

bool AStateAIController::TryArrestTarget()
{
	if (ArrestRange <= 0.0f || !IsValid(TargetPlayer) || IsPawnIncapacitated()) return false;

	const APawn* MyPawn = GetPawn();
	const UBiometricsComponent* BioComp = TargetPlayer->FindComponentByClass<UBiometricsComponent>();
	if (!MyPawn || !BioComp || BioComp->bIsHiding || BioComp->bHasPassedOut) return false;

	const float DistToPlayer = FVector::Dist(MyPawn->GetActorLocation(), TargetPlayer->GetActorLocation());
	if (DistToPlayer > ArrestRange || !LineOfSightTo(TargetPlayer)) return false;

	UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	if (!Checkpoints || !Checkpoints->TriggerFail(ECNFailState::Arrest, GetPawn()))
	{
		return false;  // e.g. god mode: keep chasing, nothing ends
	}

	GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
	StopMovement();
	TriggerPawnCombatEvent(FName("OnArrest"));
	UE_LOG(LogCNAI, Log, TEXT("%s arrested the player at %.0f cm"), *GetNameSafe(MyPawn), DistToPlayer);
	return true;
}

void AStateAIController::EngageTarget(AActor* Target, UBiometricsComponent* BioComp)
{
	if (!Target) return;

	StopPatrolTree();

	// Engaging replaces watching: the meter is no longer ours to feed.
	StopWatchingSuspect(false);

	SetDangerContribution(BioComp);
	TargetPlayer = Target;
	bIsInvestigating = false;
	bRushInvestigation = false;

	TriggerDroneScanner(false);
	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
	GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);

	BroadcastAlertToAllies(Target, Target->GetActorLocation());

	StopMovement();
	SetFocus(TargetPlayer);
	MoveToActor(TargetPlayer, GetChaseAcceptanceRadius());

	GetWorldTimerManager().SetTimer(CombatAttackTimerHandle, this, &AStateAIController::PerformCombatAttack, AttackInterval, true, 0.4f);

	UE_LOG(LogCNAI, Log, TEXT("%s spotted %s, engaging"), *GetNameSafe(GetPawn()), *GetNameSafe(Target));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Spotted", "ALERT: YOU HAVE BEEN SPOTTED!"), ECNMessageSeverity::Alert, 3.0f);
}

void AStateAIController::BeginWatchingSuspect(UCNSuspicionComponent* Suspicion)
{
	if (!Suspicion) return;

	if (WatchedSuspicion.Get() != Suspicion)
	{
		StopWatchingSuspect(false);
	}
	WatchedSuspicion = Suspicion;

	UE_LOG(LogCNAI, Verbose, TEXT("%s sees %s in a Watched area, watching"), *GetNameSafe(GetPawn()), *GetNameSafe(Suspicion->GetOwner()));

	// AddWatcher also calls SetSuspectAttention(true) if the player is already Suspicious.
	Suspicion->AddWatcher(this);
}

void AStateAIController::StopWatchingSuspect(bool bResumePatrol)
{
	if (UCNSuspicionComponent* Suspicion = WatchedSuspicion.Get())
	{
		Suspicion->RemoveWatcher(this);
	}
	WatchedSuspicion.Reset();

	if (bSuspectAttention)
	{
		bSuspectAttention = false;
		ClearFocus(EAIFocusPriority::Gameplay);
		TriggerPawnCombatEvent(FName("OnSuspicionCleared"));

		if (bResumePatrol && TargetPlayer == nullptr && !IsPawnIncapacitated())
		{
			GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 1.0f, false);
		}
	}
}

void AStateAIController::SetSuspectAttention(bool bAttend)
{
	if (bAttend == bSuspectAttention || IsPawnIncapacitated() || TargetPlayer != nullptr) return;

	if (bAttend)
	{
		AActor* Suspect = WatchedSuspicion.IsValid() ? WatchedSuspicion->GetOwner() : nullptr;
		if (!Suspect) return;

		StopPatrolTree();
		bSuspectAttention = true;
		bIsInvestigating = false;

		// StopMovement can fire OnMoveCompleted synchronously; bSuspectAttention is already set so it
		// schedules nothing, and the timers are cleared afterwards anyway.
		StopMovement();
		GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
		GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
		TriggerDroneScanner(false);

		SetFocus(Suspect);
		TriggerPawnCombatEvent(FName("OnSuspicious"));
		UE_LOG(LogCNAI, Log, TEXT("%s is suspicious of %s, staring"), *GetNameSafe(GetPawn()), *GetNameSafe(Suspect));
	}
	else
	{
		bSuspectAttention = false;
		ClearFocus(EAIFocusPriority::Gameplay);
		TriggerPawnCombatEvent(FName("OnSuspicionCleared"));
		UE_LOG(LogCNAI, Log, TEXT("%s lost interest, back to patrol"), *GetNameSafe(GetPawn()));
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 1.0f, false);
	}
}

void AStateAIController::EngageFromSuspicion(AActor* Player)
{
	if (!Player || IsPawnIncapacitated() || TargetPlayer == Player) return;

	if (UBiometricsComponent* BioComp = Player->FindComponentByClass<UBiometricsComponent>())
	{
		EngageTarget(Player, BioComp);
	}
}

void AStateAIController::HandleGunshotHeard(AActor* Shooter, const FVector& Location)
{
	if (TargetPlayer != nullptr || bInterrogating) return;

	// Every Enforcer that watches the shooter engages in here, this one too.
	if (UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(Shooter))
	{
		Suspicion->ReportGunshotHeard();
	}
	if (TargetPlayer != nullptr) return;

	if (SeesActor(*Shooter))
	{
		EngageFromSuspicion(Shooter);
		return;
	}

	// The next shot from the same place: keep running, or keep looking around.
	if (IsRushing() && FVector::DistSquared(Location, InvestigateLocation) < FMath::Square(CNHearingUtil::SameSpotRadius)) return;

	const double Distance = GetPawn() ? FVector::Dist(GetPawn()->GetActorLocation(), Location) : 0.0;
	UE_LOG(LogCNAI, Log, TEXT("%s heard a shot %.0f m away, running there"), *GetNameSafe(GetPawn()), Distance / 100.0);

	// A shot outranks staring at somebody.
	StopWatchingSuspect(false);
	StartInvestigation(Location, -1.0f, true);
}

void AStateAIController::HandleSprintHeard(AActor* Runner, const FVector& Location)
{
	if (TargetPlayer != nullptr || bInterrogating || !GetPawn()) return;
	if (FMath::Abs(Location.Z - GetPawn()->GetActorLocation().Z) > CNHearingUtil::MaxStepHeight) return;

	if (UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(Runner))
	{
		Suspicion->ReportRunningHeard();
	}

	// He sees who is running: the suspicion meter decides.
	if (bSuspectAttention || SeesActor(*Runner)) return;

	const double Now = GetWorld()->GetTimeSeconds();
	const bool bWasInvestigating = bIsInvestigating;
	if (bWasInvestigating && (Now < NextStepMoveTime
		|| FVector::DistSquared(Location, InvestigateLocation) < FMath::Square(CNHearingUtil::SameSpotRadius))) return;

	NextStepMoveTime = Now + CNHearingUtil::StepMoveInterval;
	StartInvestigation(Location);

	if (!bWasInvestigating)
	{
		UE_LOG(LogCNAI, Log, TEXT("%s heard running steps at %s, investigating"), *GetNameSafe(GetPawn()), *Location.ToCompactString());
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("SprintHeard", "CAUTION: AN ENFORCER HEARD YOU RUNNING"), ECNMessageSeverity::Warning, 3.0f);
	}
}

bool AStateAIController::SeesActor(const AActor& Actor) const
{
	return AIPerceptionComp && AIPerceptionComp->HasActiveStimulus(Actor, UAISense::GetSenseID<UAISense_Sight>());
}

void AStateAIController::StartInvestigation(const FVector& Location, float AcceptanceRadius, bool bRush)
{
	// A quieter noise on the way does not slow him down.
	bRushInvestigation = bRush || IsRushing();
	if (bRushInvestigation)
	{
		PrepareSearch(Location);
	}
	else
	{
		// Running steps move a search that is already going on, but do not start one.
		if (!bIsInvestigating) SearchPointsLeft = 0;
		SearchOrigin = Location;
		bSearching = false;
	}

	// S7: the tree walks there itself.
	if (GetBrainTree())
	{
		if (!bBrainTreeActive) return;
		bIsInvestigating = true;
		InvestigateLocation = Location;
		LastHeardTime = GetWorld()->GetTimeSeconds();
		if (UBlackboardComponent* Board = GetBlackboardComponent())
		{
			Board->SetValueAsVector(CNBrainKeys::SearchLocation, Location);
		}
		return;
	}

	StopPatrolTree();
	bIsInvestigating = true;
	InvestigateLocation = Location;

	// Stop first: a new MoveTo aborts the patrol leg, and OnMoveCompleted answers an aborted move with a
	// patrol timer that would pull the pawn away from the investigation a second later.
	StopMovement();
	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
	GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
	TriggerDroneScanner(false);

	// A shot from a passage that is too narrow for him, or from the blind spot: he runs to its edge and searches there.
	FVector Goal = Location;
	if (bRushInvestigation && FindSpotNextTo(Location, Goal, CNSearchUtil::MaxEdgeDistance))
	{
		SearchOrigin = Goal;
	}
	MoveToLocation(Goal, AcceptanceRadius);
}

void AStateAIController::HandlePulseHeard(const FVector& Location)
{
	if (TargetPlayer != nullptr || bSuspectAttention) return;

	const bool bWasInvestigating = bIsInvestigating;
	constexpr float SameSpotRadius = 150.0f;
	if (bWasInvestigating && FVector::DistSquared(Location, InvestigateLocation) < FMath::Square(SameSpotRadius))
	{
		// Same source: keep walking, or keep scanning here for as long as the pulse is audible.
		LastHeardTime = GetWorld()->GetTimeSeconds();
		if (GetWorldTimerManager().IsTimerActive(InvestigateTimerHandle))
		{
			GetWorldTimerManager().SetTimer(InvestigateTimerHandle, this, &AStateAIController::FinishInvestigation, ScanDuration, false);
		}
		return;
	}

	StartInvestigation(Location);

	if (!bWasInvestigating)
	{
		UE_LOG(LogCNAI, Log, TEXT("%s hears the player's pulse at %s, investigating"), *GetNameSafe(GetPawn()), *Location.ToCompactString());
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("PulseHeard", "UNIT-93 HEARS YOUR PULSE"), ECNMessageSeverity::Warning, 3.0f);
	}
}

void AStateAIController::PrepareSearch(const FVector& Location)
{
	SearchPointsLeft = EnemyArchetype == EEnemyArchetype::HumanEnforcer ? SearchPoints : 0;
	SearchOrigin = Location;
	bSearching = false;
}

bool AStateAIController::MoveToNextSearchPoint()
{
	if (!bIsInvestigating || SearchPointsLeft <= 0 || IsPawnIncapacitated()) return false;
	--SearchPointsLeft;

	FVector Point;
	if (!FindSearchPoint(Point)) return false;

	// Set first: a move that ends at once calls OnMoveCompleted from inside MoveToLocation.
	bSearching = true;
	bRushInvestigation = false;
	InvestigateLocation = Point;
	UE_LOG(LogCNAI, Log, TEXT("%s searches at %s, %d more point(s)"), *GetNameSafe(GetPawn()), *Point.ToCompactString(), SearchPointsLeft);

	TriggerDroneScanner(false);
	return MoveToLocation(Point) != EPathFollowingRequestResult::Failed;
}

bool AStateAIController::FindSearchPoint(FVector& OutPoint) const
{
	const APawn* MyPawn = GetPawn();
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!MyPawn || !NavSys) return false;

	// The player may have fired from a place without NavMesh. This Enforcer stands as close as he could get.
	FNavLocation Origin;
	if (!NavSys->ProjectPointToNavigation(SearchOrigin, Origin, FVector(200.0, 200.0, 200.0)))
	{
		Origin.Location = MyPawn->GetNavAgentLocation();
	}

	TArray<FVector> Taken;
	Taken.Add(MyPawn->GetActorLocation());
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->GetPawn() && It->bIsInvestigating) Taken.Add(It->InvestigateLocation);
	}

	double BestDistSq = FMath::Square(CNSearchUtil::MinDistance);
	bool bFound = false;
	for (int32 i = 0; i < CNSearchUtil::NumCandidates; ++i)
	{
		FNavLocation Candidate;
		if (!NavSys->GetRandomReachablePointInRadius(Origin.Location, SearchRadius, Candidate)) continue;

		double NearestSq = TNumericLimits<double>::Max();
		for (const FVector& Spot : Taken)
		{
			NearestSq = FMath::Min(NearestSq, FVector::DistSquared2D(Candidate.Location, Spot));
		}
		// Another Enforcer may leave no free place: then take the best of them, but never the own feet.
		if (NearestSq > BestDistSq)
		{
			BestDistSq = NearestSq;
			OutPoint = Candidate.Location;
			bFound = true;
		}
	}
	return bFound;
}

void AStateAIController::FinishInvestigation()
{
	if (MoveToNextSearchPoint()) return;

	// A move that failed at once has started it again.
	GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
	bIsInvestigating = false;
	bSearching = false;
	ResumePatrol();
}

void AStateAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);

	// While a tree runs, its tasks decide what happens after a move.
	if (IsPawnIncapacitated() || bPatrolTreeActive || bBrainTreeActive) return;

	if (TargetPlayer != nullptr)
	{
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ChaseUpdate, 0.2f, false);
		return;
	}

	// Staring at a suspect: stay put, no scanner, no new patrol leg.
	if (bSuspectAttention)
	{
		return;
	}

	StopMovement();
	TriggerDroneScanner(true);

	// An Enforcer that is blocked close to the goal, or on the way to a search point, looks around from where he is.
	const bool bLooksFromHere = IsSearching() || (bIsInvestigating && SearchPointsLeft > 0 && GetPawn()
		&& FVector::DistSquared2D(GetPawn()->GetActorLocation(), SearchOrigin) < FMath::Square(CNSearchUtil::ArrivedDistance));
	if (!Result.IsSuccess() && !bLooksFromHere)
	{
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, 1.0f, false);
		return;
	}

	if (bIsInvestigating)
	{
		GetWorldTimerManager().SetTimer(InvestigateTimerHandle, this, &AStateAIController::FinishInvestigation,
			bSearching ? SearchLookSeconds : ScanDuration, false);
		return;
	}

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ResumePatrol, ScanDuration, false);
}

#undef LOCTEXT_NAMESPACE
