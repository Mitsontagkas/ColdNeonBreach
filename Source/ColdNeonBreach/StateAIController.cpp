// Fill out your copyright notice in the Description page of Project Settings.
#include "StateAIController.h"
#include "BiometricsComponent.h"
#include "HealthComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"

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
		}
		else if (InPawn->ActorHasTag(FName("HeavyGoliath")))
		{
			EnemyArchetype = EEnemyArchetype::HeavyGoliath;
			AttackRange = 350.0f;
			AttackBPMPenalty = 40.0f;
			AttackInterval = 2.2f;
		}
		else
		{
			EnemyArchetype = EEnemyArchetype::SurveillanceDrone;
			AttackRange = 180.0f;
			AttackBPMPenalty = 25.0f;
			AttackInterval = 2.0f;
		}
	}

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::MoveToRandomWaypoint, 1.0f, false);
}

void AStateAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

#if !UE_BUILD_SHIPPING
	if (bDrawDebugAI)
	{
		if (APawn* MyPawn = GetPawn())
		{
			const FVector Loc = MyPawn->GetActorLocation();
			const FVector Forward = MyPawn->GetActorForwardVector();
			const float HalfAngleRad = FMath::DegreesToRadians(VisionConeHalfAngleDegrees);

			const FColor ConeColor = (TargetPlayer != nullptr) ? FColor::Red : (bIsInvestigating ? FColor::Yellow : FColor::Green);
			DrawDebugCone(GetWorld(), Loc, Forward, SightConfig->SightRadius, HalfAngleRad, HalfAngleRad, 12, ConeColor, false, -1.0f, 0, 1.5f);
		}
	}
#endif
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
				if (Distance <= AlertBroadcastRadius)
				{
					OtherAI->ReceiveAllyAlert(SpottedPlayer, TargetLocation);
					AlliesAlerted++;

					if (bDrawDebugAI)
					{
						DrawDebugLine(GetWorld(), MyPawn->GetActorLocation() + FVector(0, 0, 60), AllyPawn->GetActorLocation() + FVector(0, 0, 60), FColor::Magenta, false, 2.5f, 0, 2.5f);
					}
				}
			}
		}
	}

	if (AlliesAlerted > 0 && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Magenta,
			FString::Printf(TEXT("TACTICAL NET: %s broadcast player coordinates to %d nearby unit(s)!"), *GetNameSafe(MyPawn), AlliesAlerted));
	}
}

void AStateAIController::ReceiveAllyAlert(AActor* SpottedPlayer, const FVector& TargetLocation)
{
	if (IsPawnIncapacitated() || TargetPlayer != nullptr) return;

	bIsInvestigating = true;
	TriggerDroneScanner(false);
	GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
	GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);

	MoveToLocation(TargetLocation, 100.0f);
}

void AStateAIController::PerformCombatAttack()
{
	if (IsPawnIncapacitated() || !TargetPlayer)
	{
		GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
		return;
	}

	APawn* MyPawn = GetPawn();
	if (!MyPawn) return;

	UBiometricsComponent* BioComp = TargetPlayer->FindComponentByClass<UBiometricsComponent>();
	if (!BioComp || BioComp->bIsHiding || BioComp->bHasPassedOut)
	{
		GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
		return;
	}

	const float DistToPlayer = FVector::Dist(MyPawn->GetActorLocation(), TargetPlayer->GetActorLocation());

	if (DistToPlayer <= (AttackRange + 120.0f) && LineOfSightTo(TargetPlayer))
	{
		BioComp->IncreaseBPM(AttackBPMPenalty);

		TriggerPawnCombatEvent(FName("OnPerformAttack"));

		if (bDrawDebugAI)
		{
			DrawDebugLine(GetWorld(), MyPawn->GetActorLocation() + FVector(0, 0, 50), TargetPlayer->GetActorLocation() + FVector(0, 0, 50), FColor::Red, false, 0.4f, 0, 3.0f);
		}

		if (GEngine)
		{
			FString AttackerTitle = TEXT("UNIT-93 DRONE SHOCK");
			if (EnemyArchetype == EEnemyArchetype::HumanEnforcer) AttackerTitle = TEXT("ENFORCER SUPPRESSION FIRE");
			else if (EnemyArchetype == EEnemyArchetype::HeavyGoliath) AttackerTitle = TEXT("GOLIATH HEAVY PULSE");

			GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Red,
				FString::Printf(TEXT("%s HIT OPERATIVE! (+%.0f BPM)"), *AttackerTitle, AttackBPMPenalty));
		}
	}
}

void AStateAIController::OnTargetDetected(AActor* Actor, FAIStimulus Stimulus)
{
	if (IsPawnIncapacitated() || !Actor || Actor == GetPawn()) return;

	const FAISenseID SightID = UAISense::GetSenseID<UAISense_Sight>();
	const FAISenseID HearingID = UAISense::GetSenseID<UAISense_Hearing>();

	if (Stimulus.Type == HearingID && Stimulus.WasSuccessfullySensed())
	{
		if (TargetPlayer == nullptr)
		{
			bIsInvestigating = true;
			TriggerDroneScanner(false);
			GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
			GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);

			MoveToLocation(Stimulus.StimulusLocation);

			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Yellow, TEXT("AI ALERT: SUSPICIOUS NOISE DETECTED! INVESTIGATING..."));
			}
		}
		return;
	}

	if (UBiometricsComponent* BioComp = Actor->FindComponentByClass<UBiometricsComponent>())
	{
		if (Stimulus.Type == SightID)
		{
			if (Stimulus.WasSuccessfullySensed())
			{
				if (BioComp->bIsHiding)
				{
					if (TargetPlayer == Actor)
					{
						TargetPlayer = nullptr;
						BioComp->SetInDangerZone(false);
						GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);
						StopMovement();
						MoveToRandomWaypoint();
					}
					return;
				}

				if (!IsTargetInVisionCone(Actor)) return;

				BioComp->SetInDangerZone(true);
				TargetPlayer = Actor;
				bIsInvestigating = false;

				TriggerDroneScanner(false);
				GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
				GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);

				BroadcastAlertToAllies(Actor, Actor->GetActorLocation());

				StopMovement();
				SetFocus(TargetPlayer);
				MoveToActor(TargetPlayer, FMath::Max(80.0f, AttackRange - 50.0f));

				GetWorldTimerManager().SetTimer(CombatAttackTimerHandle, this, &AStateAIController::PerformCombatAttack, AttackInterval, true, 0.4f);

				if (GEngine)
				{
					GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Red, TEXT("HOSTILE SPOTTED! ENGAGING & ALERTING SQUAD!"));
				}
			}
			else
			{
				BioComp->SetInDangerZone(false);

				if (TargetPlayer == Actor)
				{
					TargetPlayer = nullptr;
					bIsInvestigating = true;

					ClearFocus(EAIFocusPriority::Gameplay);
					StopMovement();
					GetWorldTimerManager().ClearTimer(PatrolTimerHandle);
					GetWorldTimerManager().ClearTimer(InvestigateTimerHandle);
					GetWorldTimerManager().ClearTimer(CombatAttackTimerHandle);

					MoveToLocation(Stimulus.StimulusLocation);

					if (GEngine)
					{
						GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Orange, TEXT("TARGET LOST! SQUAD MOVING TO LAST KNOWN POSITION..."));
					}
				}
			}
		}
	}
}

void AStateAIController::MoveToRandomWaypoint()
{
	if (IsPawnIncapacitated())
	{
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::MoveToRandomWaypoint, 1.0f, false);
		return;
	}

	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	ClearFocus(EAIFocusPriority::Gameplay);
	TriggerDroneScanner(false);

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

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::MoveToRandomWaypoint, 1.0f, false);
}

void AStateAIController::ChaseUpdate()
{
	if (IsPawnIncapacitated()) return;

	if (TargetPlayer != nullptr)
	{
		SetFocus(TargetPlayer);
		MoveToActor(TargetPlayer, FMath::Max(80.0f, AttackRange - 50.0f));
	}
}

void AStateAIController::FinishInvestigation()
{
	bIsInvestigating = false;
	MoveToRandomWaypoint();
}

void AStateAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);

	if (IsPawnIncapacitated()) return;

	if (TargetPlayer != nullptr)
	{
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::ChaseUpdate, 0.2f, false);
		return;
	}

	StopMovement();
	TriggerDroneScanner(true);

	if (!Result.IsSuccess())
	{
		GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::MoveToRandomWaypoint, 1.0f, false);
		return;
	}

	if (bIsInvestigating)
	{
		GetWorldTimerManager().SetTimer(InvestigateTimerHandle, this, &AStateAIController::FinishInvestigation, ScanDuration, false);
		return;
	}

	GetWorldTimerManager().SetTimer(PatrolTimerHandle, this, &AStateAIController::MoveToRandomWaypoint, ScanDuration, false);
}

