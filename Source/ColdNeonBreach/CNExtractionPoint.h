// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "CNExtractionPoint.generated.h"

class UBiometricsComponent;
class UStaticMeshComponent;
class UTacticalComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCNExtractionCompletedSignature);

/**
 * The Core console of Zone C (C7): the final extraction of the slice.
 *
 * The player holds Interact. While they hold it, Progress fills and their BPM climbs; letting go
 * (UTacticalComponent::StopInteract) pauses it and keeps Progress, so they can calibrate and come back.
 * Calibrating, holding the breath, hiding or walking away also pause it, so BPM never falls while it fills.
 *
 * Progress is stored in UCNCheckpointSubsystem, so up to ProgressKeptAfterFail of it survives a respawn.
 */
UCLASS()
class COLDNEONBREACH_API ACNExtractionPoint : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ACNExtractionPoint();

	virtual void Tick(float DeltaTime) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Extraction|Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	/** Seconds of holding needed to go from 0 to 100%. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extraction", meta = (ClampMin = "1", Units = "s"))
	float ExtractionSeconds = 45.0f;

	/** BPM added per second while holding. A player standing still recovers 4 per second, so 8 is a net +4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extraction", meta = (ClampMin = "0"))
	float BPMPerSecond = 8.0f;

	/** The link breaks when the player is farther than this from the console. Keep it above the 260 cm interaction reach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extraction", meta = (ClampMin = "0", Units = "cm"))
	float BreakDistance = 320.0f;

	/** The most progress (0-1) the player still has after a fail and respawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extraction", meta = (ClampMin = "0", ClampMax = "1"))
	float ProgressKeptAfterFail = 0.5f;

	/** Fires once at 100%. The ending cinematic starts here. */
	UPROPERTY(BlueprintAssignable, Category = "Extraction")
	FOnCNExtractionCompletedSignature OnExtractionCompleted;

	/** The player started holding (loop sound, lights). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Extraction")
	void OnExtractionStarted();

	/** The hold ended: released, interrupted, passed out or completed. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Extraction")
	void OnExtractionStopped();

	/** 0-1. */
	UFUNCTION(BlueprintPure, Category = "Extraction")
	float GetProgress() const { return Progress; }

	UFUNCTION(BlueprintPure, Category = "Extraction")
	bool IsExtracting() const { return bExtracting; }

	/** Pauses the extraction and keeps the progress. Called when the player lets go of Interact. */
	void StopExtraction();

	/** Console CN.Extraction.Set: sets the progress (0-1) and allows another run. */
	void DebugSetProgress(float NewProgress);

	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTacticalComponent> PlayerTactical;

	UPROPERTY(Transient)
	TObjectPtr<UBiometricsComponent> PlayerBiometrics;

	float Progress = 0.0f;
	bool bExtracting = false;
	bool bCompleted = false;

	/** False when the player calms down, hides or stands too far away. */
	bool CanHoldLink() const;
	void SetProgress(float NewProgress);
	void Complete();
};
