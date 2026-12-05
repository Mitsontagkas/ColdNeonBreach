// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Terminal.h"
#include "TacticalComponent.generated.h"

class UBiometricsComponent;
class AEMPDecoy;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractionPromptChangedSignature, bool, bCanInteract, FText, PromptText);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEMPCountChangedSignature, int32, NewEMPCount);
// NEW: Updates the Hacking Minigame UI at every step!
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnHackMinigameUpdatedSignature, bool, bIsActive, FText, ProtocolTitle, const TArray<int32>&, TargetSequence, int32, CurrentStepIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnAmmoChangedSignature, int32, CurrentAmmo, int32, MaxAmmo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChangedSignature, bool, bIsAiming);

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UTacticalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTacticalComponent();

protected:
	virtual void BeginPlay() override;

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

	FText LastPromptText;
	void PerformInteractionTrace();
	void PrintHackSequenceStatus() const;

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	UStaticMeshComponent* DoorPanelMesh;
	// -THIRD-PERSON RAYCAST ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	float MaxCameraTraceDistance = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	float MaxBodyInteractionDistance = 260.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Interaction")
	bool bDrawDebugTrace = true;

	// --- HACKING STRESS ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Hacking")
	float HackingStressBPMPerSecond = 18.0f;

	// --- EMP INVENTORY ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Gadgets")
	int32 EMPChips = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Gadgets")
	TSubclassOf<AEMPDecoy> DecoyClass;

	// --- DELEGATES ---
	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnInteractionPromptChangedSignature OnInteractionPromptChanged;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnEMPCountChangedSignature OnEMPCountChanged;

	UPROPERTY(BlueprintAssignable, Category = "Tactical|Events")
	FOnHackMinigameUpdatedSignature OnHackMinigameUpdated;

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void TryInteract();

	void StartTerminalHack(ATerminal* TargetTerminal);

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void StartHacking();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void StopHacking();

	UFUNCTION(BlueprintCallable, Category = "Tactical|Actions")
	void SubmitHackInput(int32 InputDigit);

	UFUNCTION(BlueprintPure, Category = "Tactical|Queries")
	bool IsCurrentlyHacking() const;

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

	// --- CAMERA SUBSYSTEM (5-6/8 RUBRIC: ADS ZOOM & CAMERA SHAKE) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	float DefaultFOV = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	float AimDownSightsFOV = 65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	float AimInterpSpeed = 12.0f;

	float CurrentCameraFOV = 90.0f;
	float TraumaShakeIntensity = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Camera")
	TSubclassOf<class UCameraShakeBase> CombatCameraShakeClass;

	UFUNCTION(BlueprintCallable, Category = "Tactical|Camera")
	void TriggerCameraShake(float Intensity = 1.0f);

	
	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatToggleDebugVisuals();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatToggleGodMode();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatGrantResources();

	UFUNCTION(BlueprintCallable, Category = "Tactical|DebugCheats")
	void CheatUnlockAllDoors();
};
