// Cold Neon: Breach - social stealth suspicion meter (vertical slice build order, S1, GDD 3.1-3.2).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CNSuspicionComponent.generated.h"

class AStateAIController;
class ACNWatchedVolume;

UENUM(BlueprintType)
enum class ECNSuspicionLevel : uint8
{
	/** Nobody cares about you. */
	Calm,
	/** An Enforcer stops and stares at you (S3 interrogation hooks in here). */
	Suspicious,
	/** The meter hit 100%: the Enforcers that see you engage (chase, arrest). */
	Alert
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCNSuspicionChangedSignature, float, Suspicion, ECNSuspicionLevel, Level);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNWatchedChangedSignature, bool, bWatched);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNGazeDownChangedSignature, bool, bGazeDown);

/**
 * One suspicion meter (0-100) on Kaelen, filled by every Enforcer that sees them inside a Watched volume.
 *
 * Watched = inside an ACNWatchedVolume (public spaces: A3 concourse, B1, B4). Being seen there is allowed;
 * the meter only rises for suspicious behaviour while at least one Enforcer has line of sight: running,
 * walking against the crowd flow, staring at faces, a high BPM read by the biometric visor at close range,
 * hacking, and drawing or firing the stun gun (instant 100%). Outside Watched (restricted or Alone) the
 * Enforcers keep the old rule: being seen is the crime, instant Alert.
 *
 * Enforcers register themselves as watchers (AStateAIController). Drones, Goliath and cameras are not
 * affected (S2, S6, S7, S5). Add this component to the player pawn (SandboxCharacter_Mover).
 */
UCLASS(ClassGroup = (ColdNeon), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UCNSuspicionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCNSuspicionComponent();

	static UCNSuspicionComponent* FindOn(const AActor* Actor);

	// ---------------------------------------------------------------------------------------------
	// Tuning (all values [TUNE], per second unless noted)
	// ---------------------------------------------------------------------------------------------

	/** Moving at or above UBiometricsComponent::SprintSpeedThreshold in view. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float RunGainPerSecond = 25.0f;

	/** Walking against the volume's crowd flow arrow (only volumes with bHasCrowdFlow). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float AgainstFlowGainPerSecond = 15.0f;

	/** Below this dot product between your move direction and the flow arrow you walk "against" it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "-1", ClampMax = "1"))
	float AgainstFlowDot = -0.5f;

	/** Minimum speed (cm/s) for the crowd flow check, so standing still is never "against" the crowd. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float FlowMinSpeed = 100.0f;

	/** Looking straight at an Enforcer's face. Gaze down cancels it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float GazeGainPerSecond = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float GazeRange = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "1", ClampMax = "45"))
	float GazeHalfAngleDegrees = 10.0f;

	/** Biometric visor: an Enforcer this close (cm) reads your heart rate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float VisorRange = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float VisorBPMThreshold = 100.0f;

	/** Gain per second for every BPM above VisorBPMThreshold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float VisorGainPerBPM = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float HackingGainPerSecond = 30.0f;

	/** An Enforcer hears you run inside Watched, but nobody sees you. In view RunGainPerSecond counts instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains", meta = (ClampMin = "0"))
	float HeardRunGainPerSecond = 12.0f;

	/** A shot that an Enforcer heard raises the Alert, and the meter stays full for this long. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Decay", meta = (ClampMin = "0", Units = "s"))
	float GunshotAlertSeconds = 15.0f;

	/** Aiming or firing the stun gun in view of an Enforcer inside Watched = instant 100%. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Gains")
	bool bWeaponInstantAlert = true;

	/** Seconds without any gain before the meter starts to drop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Decay", meta = (ClampMin = "0"))
	float DecayDelay = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Decay", meta = (ClampMin = "0"))
	float DecayPerSecond = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Decay", meta = (ClampMin = "1"))
	float GazeDownDecayMultiplier = 2.0f;

	/** Calm -> Suspicious at or above this value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Levels", meta = (ClampMin = "1", ClampMax = "99"))
	float SuspiciousThreshold = 50.0f;

	/** Suspicious -> Calm below this value (lower than SuspiciousThreshold so the level does not flicker). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Levels", meta = (ClampMin = "0", ClampMax = "99"))
	float CalmThreshold = 30.0f;

	/** Alert -> Suspicious below this value, once no Enforcer is chasing you or searching for you any more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Levels", meta = (ClampMin = "0", ClampMax = "99"))
	float AlertResetThreshold = 50.0f;

	/** Draws watcher lines and the meter on screen (also: console CN.Suspicion.Debug). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suspicion|Debug")
	bool bDrawDebug = false;

	// ---------------------------------------------------------------------------------------------
	// Events
	// ---------------------------------------------------------------------------------------------

	/** Meter value (0-100) or level changed. */
	UPROPERTY(BlueprintAssignable, Category = "Suspicion|Events")
	FOnCNSuspicionChangedSignature OnSuspicionChanged;

	/** Entered or left a Watched volume. */
	UPROPERTY(BlueprintAssignable, Category = "Suspicion|Events")
	FOnCNWatchedChangedSignature OnWatchedChanged;

	/** Gaze down started or ended (narrow the FOV / add a vignette in Blueprint). */
	UPROPERTY(BlueprintAssignable, Category = "Suspicion|Events")
	FOnCNGazeDownChangedSignature OnGazeDownChanged;

	// ---------------------------------------------------------------------------------------------
	// API
	// ---------------------------------------------------------------------------------------------

	/** Bind to the gaze down input action (hold): Started -> true, Completed -> false. */
	UFUNCTION(BlueprintCallable, Category = "Suspicion")
	void SetGazeDown(bool bNewGazeDown);

	UFUNCTION(BlueprintPure, Category = "Suspicion")
	bool IsGazeDown() const { return bGazeDown; }

	/** 0-100. */
	UFUNCTION(BlueprintPure, Category = "Suspicion")
	float GetSuspicion() const { return Suspicion; }

	UFUNCTION(BlueprintPure, Category = "Suspicion")
	ECNSuspicionLevel GetLevel() const { return Level; }

	UFUNCTION(BlueprintPure, Category = "Suspicion")
	bool IsAlerted() const { return Level == ECNSuspicionLevel::Alert; }

	/** Inside at least one ACNWatchedVolume. */
	UFUNCTION(BlueprintPure, Category = "Suspicion")
	bool IsWatched() const { return bWatched; }

	/** Enforcers currently watching you without engaging. */
	UFUNCTION(BlueprintPure, Category = "Suspicion")
	int32 GetWatcherCount() const;

	/** For scanners, scripted beats and later systems (S3). Positive raises, negative lowers. */
	UFUNCTION(BlueprintCallable, Category = "Suspicion")
	void AddSuspicion(float Amount);

	UFUNCTION(BlueprintCallable, Category = "Suspicion")
	void SetSuspicion(float NewSuspicion);

	/** S3: no gain, no decay and no Alert while an Enforcer asks questions. SetSuspicion still works. */
	void SetFrozen(bool bNewFrozen);

	/** S3: no decay for this long. Repeated while an Enforcer walks up to the player. */
	void HoldDecay(float Seconds) { DecayHoldLeft = FMath::Max(DecayHoldLeft, Seconds); }

	// Called by AStateAIController when an Enforcer hears you.
	void ReportGunshotHeard();
	void ReportRunningHeard();

	// Called by AStateAIController (Enforcers) when they start / stop seeing you inside Watched.
	void AddWatcher(AStateAIController* Watcher);
	void RemoveWatcher(AStateAIController* Watcher);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	float Suspicion = 0.0f;
	ECNSuspicionLevel Level = ECNSuspicionLevel::Calm;
	bool bWatched = false;
	bool bGazeDown = false;
	float TimeSinceGain = 0.0f;
	bool bFrozen = false;
	float DecayHoldLeft = 0.0f;
	/** > 0 = an Enforcer heard running steps a moment ago. */
	float HeardRunLeft = 0.0f;
	double LastShotMessageTime = -1000.0;
	float LastBroadcastSuspicion = -1.0f;
	int32 LastAmmo = INDEX_NONE;

	TArray<TWeakObjectPtr<AStateAIController>> Watchers;
	TWeakObjectPtr<ACNWatchedVolume> ActiveVolume;

	void UpdateWatchedState();
	void PruneWatchers();

	/** Watchers whose pawn is alive and has line of sight to the owner right now. */
	void GetSeeingWatchers(TArray<AStateAIController*>& OutSeeing) const;

	float ComputeGainPerSecond(const TArray<AStateAIController*>& Seeing) const;
	bool IsUsingWeaponInView(const TArray<AStateAIController*>& Seeing);
	bool IsAnyoneAfterOwner() const;

	void ApplySuspicion(float NewSuspicion, bool bForceBroadcast = false);
	void UpdateLevel();
	void SetLevel(ECNSuspicionLevel NewLevel);
	void RaiseAlert(const TCHAR* Reason);

	void DrawDebug(const TArray<AStateAIController*>& Seeing, float GainPerSecond) const;
};
