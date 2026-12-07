// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "StateAIController.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UAISenseConfig_Hearing;
class UBiometricsComponent;
class UHealthComponent;

UENUM(BlueprintType)
enum class EEnemyArchetype : uint8
{
	SurveillanceDrone UMETA(DisplayName = "Unit-93 Surveillance Drone (Scout)"),
	HumanEnforcer     UMETA(DisplayName = "State Police Enforcer (Ranged/Melee Guard)"),
	HeavyGoliath      UMETA(DisplayName = "Goliath Heavy Robot (Armored Enforcer)")
};

UCLASS()
class COLDNEONBREACH_API AStateAIController : public AAIController
{
	GENERATED_BODY()

public:
	AStateAIController();

protected:
	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;
public:
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	// ai perception
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|Perception")
	UAIPerceptionComponent* AIPerceptionComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|Perception")
	UAISenseConfig_Sight* SightConfig;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|Perception")
	UAISenseConfig_Hearing* HearingConfig;

	// enemies cooperetion
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Archetype")
	EEnemyArchetype EnemyArchetype = EEnemyArchetype::SurveillanceDrone;

	// the line that the ai alerts its alies
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Cooperation")
	float AlertBroadcastRadius = 3000.0f;

	// combat settings
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackRange = 200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackBPMPenalty = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackInterval = 1.8f;

	// patrol and sight settings
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Patrol")
	float PatrolRadius = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Patrol")
	float ScanDuration = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|VisionMath")
	float VisionConeHalfAngleDegrees = 75.0f;

	/** Draws vision cone, squad-alert and attack lines. Off by default (Tier 1 #5); toggled by the debug cheat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Debug")
	bool bDrawDebugAI = false;

	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	AActor* TargetPlayer = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	bool bIsInvestigating = false;

	FTimerHandle PatrolTimerHandle;
	FTimerHandle InvestigateTimerHandle;
	FTimerHandle CombatAttackTimerHandle;

	
	UFUNCTION()
	void OnTargetDetected(AActor* Actor, FAIStimulus Stimulus);

	void BroadcastAlertToAllies(AActor* SpottedPlayer, const FVector& TargetLocation);
	void ReceiveAllyAlert(AActor* SpottedPlayer, const FVector& TargetLocation);

	void PerformCombatAttack();

	void MoveToRandomWaypoint();
	void ChaseUpdate();
	void FinishInvestigation();

	bool IsTargetInVisionCone(const AActor* TargetActor) const;
	void TriggerDroneScanner(bool bEnable);
	void TriggerPawnCombatEvent(FName EventName);
	bool IsPawnIncapacitated() const;

	// --- Safety: death / stun / danger-zone bookkeeping ---
	UFUNCTION()
	void HandlePawnDied(AActor* Killer);

	UFUNCTION()
	void HandlePawnStunChanged(bool bIsStunned);

	// Adds this controller as a danger source on the target (once). Releases any previous target first.
	void SetDangerContribution(UBiometricsComponent* TargetBio);
	// Removes only this controller's own danger contribution.
	void ReleaseDangerContribution();
	// Drops target, focus, movement and all FSM timers. Used on death, stun and unpossess.
	void ResetCombatState();

	void BindToPawnHealth(APawn* InPawn);
	void UnbindFromPawnHealth();

	TWeakObjectPtr<UBiometricsComponent> DangerTargetBio;
	TWeakObjectPtr<UHealthComponent> BoundHealthComp;
};
