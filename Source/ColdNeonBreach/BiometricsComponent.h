#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BiometricsComponent.generated.h"

// Event Dispatchers (Delegates) για το UI και το Blueprint του χαρακτήρα
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnBPMChangedSignature, float, NewBPM, bool, bExhausted);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPlayerPassedOutSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNColdBreathSignature, float, Cold);

class ACNColdVolume;

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UBiometricsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBiometricsComponent();

protected:
	virtual void BeginPlay() override;

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|BPM")
	float CurrentBPM = 70.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|BPM")
	float BaseBPM = 70.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|BPM")
	float MaxBPM = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|BPM")
	float ExhaustionBPMThreshold = 145.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Movement")
	float SprintSpeedThreshold = 450.0f;

	// --- STATES  ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bIsExhausted = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bIsCalibrating = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bIsHoldingBreath = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bHasPassedOut = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|States")
	bool bIsHiding = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bIsInDangerZone = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|States")
	bool bIsHacking = false;

	/** An Enforcer (S3) or a terminal (S8) is asking questions. No movement, but breathing still works. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|States")
	bool bIsInterrogated = false;

	// Cheat Code: ιμμορταλ
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|DebugCheats")
	bool bGodMode = false;
	//  Locker
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|Stealth")
	float HidingTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|Stealth")
	float HoldBreathTime = 0.0f;

	float BreathingNoiseTimer = 0.0f;

	// --- S6: audible pulse (GDD 3.1). Alone, a high BPM is heard by the Goliath and the C5 sensors. ---

	/** Below this BPM the pulse is silent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Pulse")
	float PulseThresholdBPM = 90.0f;

	/** The pulse radius stops growing at this BPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Pulse")
	float PulseFullBPM = 160.0f;

	/** How far the pulse is heard at PulseThresholdBPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Pulse", meta = (Units = "cm"))
	float PulseMinRadius = 300.0f;

	/** How far the pulse is heard from PulseFullBPM up. The AI hearing range (2000 cm) is the hard limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Pulse", meta = (Units = "cm"))
	float PulseMaxRadius = 1500.0f;

	/** Seconds between two noise events. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Pulse", meta = (ClampMin = "0.1", Units = "s"))
	float PulseInterval = 1.0f;

	/** How far the pulse is heard right now (cm). 0 = silent: calm, passed out or inside a Watched area. */
	UFUNCTION(BlueprintPure, Category = "Biometrics|Pulse")
	float GetPulseRadius() const;

	/** Tag of the pulse noise. Only the Goliath reacts to it; the others hear NoiseTagBreathing. */
	static const FName NoiseTagPulse;
	static const FName NoiseTagBreathing;

	// --- Procedural breathing (animation only). The AnimBP reads GetBreathPose() every frame. ---

	/** Breaths per minute at BaseBPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "1", ClampMax = "60"))
	float BreathsPerMinuteAtRest = 14.0f;

	/** Breaths per minute at MaxBPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "1", ClampMax = "60"))
	float BreathsPerMinuteAtMax = 45.0f;

	/** Slow and deep while calibrating. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "1", ClampMax = "60"))
	float BreathsPerMinuteCalibrating = 8.0f;

	/** How far the chest tilts from empty to full lungs at BaseBPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "15", Units = "deg"))
	float ChestTiltAtRest = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "15", Units = "deg"))
	float ChestTiltAtMax = 6.0f;

	/** How far the shoulders rise from empty to full lungs at BaseBPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "8", Units = "cm"))
	float ShoulderLiftAtRest = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "8", Units = "cm"))
	float ShoulderLiftAtMax = 2.5f;

	/** Extra breaths per minute in full cold. The breaths also get shallower. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "30"))
	float ColdExtraBreathsPerMinute = 8.0f;

	/** Shiver of the chest in full cold, in bursts. 0 = no shivering. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "5", Units = "deg"))
	float ShiverAngle = 1.0f;

	/** Shoulders held up in full cold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Breathing", meta = (ClampMin = "0", ClampMax = "8", Units = "cm"))
	float ColdShoulderLift = 1.5f;

	/** 0 = warm, 1 = full cold. Follows the ACNColdVolume around the player in a few seconds. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|Breathing")
	float ColdAmount = 0.0f;

	/** 0 = empty lungs, 1 = full. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Biometrics|Breathing")
	float LungFill = 0.0f;

	/** Each time the player breathes out in the cold. Spawn the vapor at the head here. */
	UPROPERTY(BlueprintAssignable, Category = "Biometrics|Events")
	FOnCNColdBreathSignature OnColdBreath;

	/**
	 * What to add to the pose, for three kinds of Transform (Modify) Bone nodes, all Add to Existing:
	 * Chest = rotation of spine_05 in Bone Space, Neck = rotation of neck_01 in Bone Space (keeps the head steady),
	 * Shoulders = translation of clavicle_l and clavicle_r in Component Space.
	 */
	UFUNCTION(BlueprintPure, Category = "Biometrics|Breathing")
	void GetBreathPose(FRotator& Chest, FRotator& Neck, FVector& Shoulders) const;

	// Called by ACNColdVolume.
	void AddColdVolume(const ACNColdVolume* Volume);
	void RemoveColdVolume(const ACNColdVolume* Volume);

	// --- Running noise. Only Enforcers react to it. ---

	/** How far running steps are heard. Running = at or above SprintSpeedThreshold, the speed that also raises the BPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Movement", meta = (ClampMin = "0", Units = "cm"))
	float SprintNoiseRadius = 1200.0f;

	/** Seconds between two noise events while running. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Biometrics|Movement", meta = (ClampMin = "0.1", ClampMax = "1", Units = "s"))
	float SprintNoiseInterval = 0.4f;

	static const FName NoiseTagSprint;

	UPROPERTY(BlueprintAssignable, Category = "Biometrics|Events")
	FOnBPMChangedSignature OnBPMChanged;

	UPROPERTY(BlueprintAssignable, Category = "Biometrics|Events")
	FOnPlayerPassedOutSignature OnPlayerPassedOut;

	UFUNCTION(BlueprintPure, Category = "Biometrics|Queries")
	bool CanPlayerMove() const;

	UFUNCTION(BlueprintPure, Category = "Biometrics|Queries")
	bool CanPlayerSprint() const;

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void IncreaseBPM(float Amount);

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void DecreaseBPM(float Amount);

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void StartCalibration();

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void StopCalibration();

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void StartHoldingBreath();

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void StopHoldingBreath();

	// Legacy/Blueprint entry point. Registers this component itself as one danger source,
	// so it can never clear the danger contributed by AI controllers.
	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void SetInDangerZone(bool bInDanger);

	// Danger zone is derived from the set of sources (AI controllers) currently engaging the player.
	// Adding/removing the same source twice is harmless; destroyed sources are pruned automatically.
	void AddDangerSource(UObject* Source);
	void RemoveDangerSource(UObject* Source);

	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void PassOut();

	/** Takes the player out of play (bHasPassedOut) without the blackout broadcast. Used by Arrest/Terminated. */
	UFUNCTION(BlueprintCallable, Category = "Biometrics|Actions")
	void Incapacitate();

private:
	// Weak so a destroyed AI can never keep the player stuck in the danger zone.
	TArray<TWeakObjectPtr<UObject>> DangerSources;

	void RefreshDangerZone();

	/** Reports the pulse as a noise every PulseInterval while it is audible. */
	void UpdatePulseNoise(float DeltaTime);
	float PulseNoiseTimer = 0.0f;

	TArray<TWeakObjectPtr<const ACNColdVolume>> ColdVolumes;

	void UpdateCold(float DeltaTime);

	/** Moves LungFill. Also runs in god mode. */
	void UpdateBreath(float DeltaTime);

	/** Position in the current breath: in from 0 to InhaleShare, out from there to 1. */
	float BreathPhase = 0.0f;
	bool bBreathHeld = false;
	/** 0-1 between the AtRest and the AtMax sizes, smoothed so a BPM jump does not snap the pose. */
	float BreathDepth = 0.0f;
	/** Fades the whole effect out when the player is out of play. */
	float BreathWeight = 1.0f;
	float ShiverTime = 0.0f;

	void UpdateSprintNoise(float DeltaTime, float Speed);
	float SprintNoiseTimer = 0.0f;
};