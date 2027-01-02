// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Terminal.h"
#include "TacticalComponent.generated.h"

class UBiometricsComponent;
class ACNExtractionPoint;
class AEMPDecoy;
class UCameraShakeBase;
class APlayerController;
class APawn;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractionPromptChangedSignature, bool, bCanInteract, FText, PromptText);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEMPCountChangedSignature, int32, NewEMPCount);
// NEW: Updates the Hacking Minigame UI at every step!
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnHackMinigameUpdatedSignature, bool, bIsActive, FText, ProtocolTitle, const TArray<int32>&, TargetSequence, int32, CurrentStepIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnAmmoChangedSignature, int32, CurrentAmmo, int32, MaxAmmo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChangedSignature, bool, bIsAiming);
// C7 extraction: sent every frame while the player holds it, and once with bIsActive = false when it stops.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnExtractionUpdatedSignature, bool, bIsActive, float, Progress);

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UTacticalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTacticalComponent();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY()
	UBiometricsComponent* BiometricsComp = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tactical|Interaction")
	AActor* FocusedActor = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tactical|Interaction")
	AActor* ActiveHidingSpot = nullptr;

	// --- HACKING MINIGAME ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tactical|Hacking")
	ATerminal* ActiveTerminal = nullptr;

	FHackingProtocolRow ActiveProtocolData;
	int32 CurrentHackStepIndex = 0;

	/** The HUD hides the key sequence until Whisper solves the puzzle on the phone. */
	bool bHackSequenceLocked = false;

	FText LastPromptText;
	void PerformInteractionTrace();
	void PrintHackSequenceStatus() const;
	void BroadcastHackStep();

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	// -THIRD-PERSON RAYCAST ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	float MaxCameraTraceDistance = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	float MaxBodyInteractionDistance = 260.0f;

	/** Draws interaction/weapon traces. Off by default (Tier 1 #5); toggled by CheatToggleDebugVisuals. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	bool bDrawDebugTrace = false;

	// --- HACKING STRESS ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Hacking")
	float HackingStressBPMPerSecond = 18.0f;

	// --- EMP INVENTORY ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Gadgets")
	int32 EMPChips = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Gadgets")
	TSubclassOf<AEMPDecoy> DecoyClass;

	/** A throw aimed this close to the middle of an enemy's body goes to that enemy. 0 = no aim assist. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Gadgets", meta = (ClampMin = "0", Units = "cm"))
	float EMPAimAssistRadius = 120.0f;

	// --- DELEGATES ---
	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnInteractionPromptChangedSignature OnInteractionPromptChanged;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnEMPCountChangedSignature OnEMPCountChanged;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnHackMinigameUpdatedSignature OnHackMinigameUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnExtractionUpdatedSignature OnExtractionUpdated;

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void TryInteract();

	/** The player let go of Interact (IA_CN_Interact, Completed). Ends an interaction that needs holding, like the C7 extraction. */
	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void StopInteract();

	/** Set by the extraction point while the player holds it, null when it stops. */
	void SetActiveExtraction(ACNExtractionPoint* NewExtraction);

	void StartTerminalHack(ATerminal* TargetTerminal);

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void StartHacking();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void StopHacking();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void SubmitHackInput(int32 InputDigit);

	UFUNCTION(BlueprintPure, Category = "Tactical|Queries")
	bool IsCurrentlyHacking() const;

	/** Kaelen waits for the code that Whisper gets from the Signal Route puzzle. */
	bool IsHackSequenceLocked() const { return bHackSequenceLocked; }

	/** Shows the key sequence to Kaelen: Whisper solved the puzzle, or she is gone (bFromWhisper = false). */
	void UnlockHackSequence(bool bFromWhisper);

	/** Finishes the active hack successfully (key sequence done). */
	void CompleteActiveHack();

	/**
	 * Breach error: +ErrorPenaltyBPM, AI hearing noise, HUD alert, key sequence reset.
	 * Used by a wrong key and by a Signal Route ICE trace.
	 */
	void ApplyHackError(const FText& HUDMessage, FName NoiseTag);

	/** Protocol of the terminal being hacked. False when not hacking. */
	bool GetActiveHackProtocol(FHackingProtocolRow& OutProtocol) const;

	ATerminal* GetActiveTerminal() const { return ActiveTerminal; }

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void AddEMPChip(int32 Amount = 1);

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void ThrowEMP();

	void SetActiveHidingSpot(AActor* NewHidingSpot);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Combat")
	int32 CurrentAmmo = 8;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Combat")
	int32 MaxAmmo = 8;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Combat")
	float WeaponDamage = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Combat")
	float WeaponRange = 3500.0f;

	/** How far Enforcers hear a shot. Drones and the Goliath hear up to 2000 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Weapon", meta = (ClampMin = "0", Units = "cm"))
	float GunshotNoiseRadius = 4500.0f;

	/** Tag of the noise of a shot. For an Enforcer it proves guilt (AStateAIController::HandleGunshotHeard). */
	static const FName NoiseTagGunshot;

	/** Impulse (kg*cm/s) applied at the hit point of any simulating body that is shot (crates, constrained props). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Combat", meta = (ClampMin = "0"))
	float WeaponImpulse = 6000.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tactical|Combat")
	bool bIsAiming = false;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnAmmoChangedSignature OnAmmoChanged;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnAimStateChangedSignature OnAimStateChanged;

	UFUNCTION(BlueprintCallable, Category = "Tactical|Combat")
	void FireWeapon();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Combat")
	void ReloadWeapon();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Combat")
	void SetAiming(bool bNewAiming);

	// --- CAMERA SUBSYSTEM (ADS & CAMERA SHAKE) ---
	// ADS zoom + shoulder offset come from the GASP GameplayCameras Aim rigs (CameraRig_*_Aim).
	// SandboxCharacter_Mover binds OnAimStateChanged -> PlayerInputState.WantsToAim, so the
	// CameraDirector switches to the Aim rig only when SetAiming() allows it.

	/** Weapon fire shake (one-shot, e.g. CS_CN_WeaponFire). Played by FireWeapon(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	TSubclassOf<UCameraShakeBase> CombatCameraShakeClass;

	/** Shake played when an enemy attack lands on the player (one-shot, e.g. CS_CN_Hit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	TSubclassOf<UCameraShakeBase> HitCameraShakeClass;

	/** Looping stress shake (Duration 0 = infinite, e.g. CS_CN_Stress). Its ShakeScale follows the BPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	TSubclassOf<UCameraShakeBase> StressCameraShakeClass;

	/** BPM at which the stress shake starts (scale 0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera", meta = (ClampMin = 0))
	float StressShakeStartBPM = 140.0f;

	/** BPM at which the stress shake reaches StressShakeMaxScale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera", meta = (ClampMin = 0))
	float StressShakeFullBPM = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera", meta = (ClampMin = 0))
	float StressShakeMaxScale = 1.0f;

	/** Plays CombatCameraShakeClass on the owning player's camera. */
	UFUNCTION(BlueprintCallable, Category = "Tactical|Camera")
	void TriggerCameraShake(float Intensity = 1.0f);

	/** Plays HitCameraShakeClass on the owning player's camera. Called by enemies when an attack lands. */
	UFUNCTION(BlueprintCallable, Category = "Tactical|Camera")
	void TriggerHitShake(float Intensity = 1.0f);

private:
	/** The extraction the player is holding right now. */
	TWeakObjectPtr<ACNExtractionPoint> ActiveExtraction;

	/** Running instance of StressCameraShakeClass (null while BPM is below StressShakeStartBPM). */
	TWeakObjectPtr<UCameraShakeBase> ActiveStressShake;

	APlayerController* GetOwnerPlayerController() const;

	/** The stunnable enemy closest to the aim line, within EMPAimAssistRadius and in plain view of the hand. */
	const APawn* FindEMPAimAssistTarget(const FVector& AimStart, const FVector& AimDir, float AimLength, const FVector& HandLocation) const;
	void UpdateStressShake();
	void StopStressShake(bool bImmediately);
	void PlayOneShotShake(TSubclassOf<UCameraShakeBase> ShakeClass, float Scale) const;

public:

	
	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatToggleDebugVisuals();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatToggleGodMode();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatGrantResources();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatUnlockAllDoors();
};
