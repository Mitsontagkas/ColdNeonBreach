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
class UCNSuspicionComponent;
class UBehaviorTree;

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

	/** An Enforcer that spots the player calls other Enforcers this far away. Everybody else uses AlertBroadcastRadius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Cooperation", meta = (Units = "cm"))
	float EnforcerCallRadius = 4500.0f;

	// --- Search (Enforcers): after a shot, an ally's alarm, or when the player got out of sight ---

	/** How many points each Enforcer looks at before he goes back to his patrol. 0 = no search. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Search", meta = (ClampMin = "0", ClampMax = "6"))
	int32 SearchPoints = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Search", meta = (ClampMin = "300", Units = "cm"))
	float SearchRadius = 1200.0f;

	/** He looks around this long at every point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Search", meta = (ClampMin = "0.5", Units = "s"))
	float SearchLookSeconds = 2.5f;

	// combat settings
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackRange = 200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackBPMPenalty = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float AttackInterval = 1.8f;

	/** Within this distance (and line of sight) in Combat the pawn grabs the player: Arrest fail state. 0 = never.
	 *  Set per archetype in OnPossess (Enforcer 150 cm). The pawn also chases to this distance instead of AttackRange. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	float ArrestRange = 0.0f;

	/** A landed attack ends the run: Terminated fail state (Goliath). Set per archetype in OnPossess. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Combat")
	bool bAttackTerminates = false;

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

	/** On the way to a shot or to an ally's alarm: run, do not walk. The pawn's Blueprint sets the speed. */
	UFUNCTION(BlueprintPure, Category = "AI|State")
	bool IsRushing() const { return bIsInvestigating && bRushInvestigation; }

	/** Nobody was at the place of the shot or the alarm: walking from point to point around it. */
	UFUNCTION(BlueprintPure, Category = "AI|State")
	bool IsSearching() const { return bIsInvestigating && bSearching; }

	/** After a shot, an alarm or a lost chase, until he gives up. Running steps alone do not count. */
	bool IsHuntingPlayer() const { return bIsInvestigating && (bRushInvestigation || bSearching || SearchPointsLeft > 0); }

	/** S1: stopped and staring at a Suspicious player inside a Watched area (no chase yet). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	bool bSuspectAttention = false;

	/** S3: asking the player questions. Nothing seen or heard pulls the Enforcer away. Set by UCNInterrogationSubsystem. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	bool bInterrogating = false;

	/** S2: BT_Patrol is running and owns the pawn's movement. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	bool bPatrolTreeActive = false;

	/** S7: the pawn's full tree (BT_Goliath) is running and the FSM only feeds its Blackboard. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|State")
	bool bBrainTreeActive = false;

	// --- S1 suspicion (Enforcers only). Called by UCNSuspicionComponent. ---

	/** Suspicion hit Alert, or the player left the Watched area in view: engage like a normal sighting. */
	void EngageFromSuspicion(AActor* Player);

	/** true = stop the patrol and stare at the suspect (Suspicious); false = back to the patrol. */
	void SetSuspectAttention(bool bAttend);

	/** Stops feeding the player's suspicion meter. bResumePatrol restarts the patrol if we were staring. */
	void StopWatchingSuspect(bool bResumePatrol);

	FTimerHandle PatrolTimerHandle;
	FTimerHandle InvestigateTimerHandle;
	FTimerHandle CombatAttackTimerHandle;

	
	UFUNCTION()
	void OnTargetDetected(AActor* Actor, FAIStimulus Stimulus);

	void BroadcastAlertToAllies(AActor* SpottedPlayer, const FVector& TargetLocation);
	void ReceiveAllyAlert(AActor* SpottedPlayer, const FVector& TargetLocation);

	void PerformCombatAttack();

	/** The old sighting reaction: focus, chase, attack timer, squad alert. */
	void EngageTarget(AActor* Target, UBiometricsComponent* BioComp);

	/** Enforcer saw the player inside a Watched area: feed the suspicion meter instead of engaging. */
	void BeginWatchingSuspect(UCNSuspicionComponent* Suspicion);

	/**
	 * A MoveTo fails at once when its goal is off the NavMesh, e.g. in a passage that is too narrow for an Enforcer.
	 * True = Location is such a place, and OutPoint is the closest spot next to it where this pawn can stand,
	 * up to MaxDistance (cm) away on each axis.
	 */
	bool FindSpotNextTo(const FVector& Location, FVector& OutPoint, double MaxDistance = 200.0) const;

	/** Arrest when the target is within ArrestRange and visible. True if the run ended. */
	bool TryArrestTarget();

	/** How close MoveToActor gets while chasing: ArrestRange for grabbers, else just inside AttackRange. */
	float GetChaseAcceptanceRadius() const;

	/** Every return to the patrol comes through here: the route's Behavior Tree, or the random patrol without a route. */
	void ResumePatrol();
	void MoveToRandomWaypoint();

	/** Runs BT_Patrol if the pawn has a CN Patrol component with a route. The tree only drives the patrol. */
	bool StartPatrolTree();
	/** Called by every FSM state that takes over (investigate, watch, chase, stun, death), before it moves the pawn. */
	void StopPatrolTree();
	void ChaseUpdate();
	/** Drops the patrol and walks to Location; OnMoveCompleted scans there and then resumes the patrol. bRush = run. */
	void StartInvestigation(const FVector& Location, float AcceptanceRadius = -1.0f, bool bRush = false);
	void FinishInvestigation();

	/** An Enforcer heard a shot: Alert, and run there. */
	void HandleGunshotHeard(AActor* Shooter, const FVector& Location);
	/** An Enforcer heard running steps: the meter rises inside Watched, and he comes to look. */
	void HandleSprintHeard(AActor* Runner, const FVector& Location);
	/** Perception sees Actor right now. It reports only changes, so a player in view gives no new sight event. */
	bool SeesActor(const AActor& Actor) const;
	bool bRushInvestigation = false;
	/** World time from which running steps may change the walking goal again. */
	double NextStepMoveTime = 0.0;

	/** The next investigation around Location ends with a search. */
	void PrepareSearch(const FVector& Location);
	/** false = no point left, back to the patrol. */
	bool MoveToNextSearchPoint();
	/** Reachable, and far from where the others look, so they split up. */
	bool FindSearchPoint(FVector& OutPoint) const;
	bool bSearching = false;
	int32 SearchPointsLeft = 0;
	FVector SearchOrigin = FVector::ZeroVector;

	/** S6: Goliath heard the player's pulse. Follows it without restarting the walk at every beat. */
	void HandlePulseHeard(const FVector& Location);
	FVector InvestigateLocation = FVector::ZeroVector;

	// --- S7: pawns with a Brain Tree in their CN Patrol component (Goliath). Blackboard keys: TargetActor
	// (Object, base class Actor) and SearchLocation (Vector). ---

	UBehaviorTree* GetBrainTree() const;
	bool StartBrainTree();
	/** Stun, death and unpossess. Clears the Blackboard, so the tree starts clean after a stun. */
	void StopBrainTree();

	/** The senses service has the player: first call = chase starts, later calls refresh LastTargetTime. */
	void UpdateBrainTarget(AActor* Player, UBiometricsComponent* Bio);
	/** The senses service gave the player up: search where they are now. No-op without a target. */
	void LoseBrainTarget();
	/** The search task ran out of time. */
	void FinishBrainSearch();

	/** Within Range horizontally and on the same floor (a player on a catwalk is out of reach). */
	bool IsWithinGrabReach(const AActor& Target, float Range) const;

	/** World time of the last noise, pulse or alert. The search task goes back to the source when it changes. */
	double LastHeardTime = 0.0;
	/** World time the senses service last saw or heard the player it is chasing. */
	double LastTargetTime = 0.0;

	bool IsTargetInVisionCone(const AActor* TargetActor) const;

	/** Sight radius and cone half-angle per archetype (GDD 4.1/4.2), set in OnPossess. */
	void ApplySightMetrics(float Radius, float HalfAngleDegrees);
	/** Upper limit for every noise. The range of each noise is set where it is made. */
	void ApplyHearingRange(float Range);
	void TriggerDroneScanner(bool bEnable);
	void TriggerPawnCombatEvent(FName EventName);
	bool IsPawnIncapacitated() const;

	// --- Safety: death / stun / danger-zone bookkeeping ---
	UFUNCTION()
	void HandlePawnDied(AActor* Killer);

	UFUNCTION()
	void HandlePawnStunChanged(bool bIsStunned);

	/** Hit and still standing: go and look where the shot came from (or raise the Alert if we saw the shooter). */
	UFUNCTION()
	void HandlePawnDamaged(AActor* DamageCauser);

	// Adds this controller as a danger source on the target (once). Releases any previous target first.
	void SetDangerContribution(UBiometricsComponent* TargetBio);
	// Removes only this controller's own danger contribution.
	void ReleaseDangerContribution();
	// Drops target, focus, movement and all FSM timers. Used on death, stun and unpossess.
	void ResetCombatState();

	void BindToPawnHealth(APawn* InPawn);
	void UnbindFromPawnHealth();

	TWeakObjectPtr<UBiometricsComponent> DangerTargetBio;
	TWeakObjectPtr<UCNSuspicionComponent> WatchedSuspicion;
	TWeakObjectPtr<UHealthComponent> BoundHealthComp;
};
