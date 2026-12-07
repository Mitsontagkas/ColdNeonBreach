// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "HidingSpot.generated.h"

class UStaticMeshComponent;
class UCameraComponent;
class USceneComponent;

UCLASS()
class COLDNEONBREACH_API AHidingSpot : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	AHidingSpot();

	// --- COMPONENTS ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HidingSpot|Components")
	USceneComponent* SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HidingSpot|Components")
	UStaticMeshComponent* SpotMesh;

	// camera inside hideout
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HidingSpot|Components")
	UCameraComponent* PeekCamera;

	// the exact poin out of the locker
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HidingSpot|Components")
	USceneComponent* ExitPoint;

	// --- settings for each locker  ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HidingSpot|Settings")
	FText EnterPromptText = FText::FromString(TEXT("HIDE"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HidingSpot|Settings")
	FText ExitPromptText = FText::FromString(TEXT("EXIT HIDING SPOT"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HidingSpot|Settings")
	float CameraBlendTime = 0.45f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HidingSpot|State")
	AActor* OccupantActor = nullptr;

	

	float SavedPlayerZ = 0.0f;

	/** View target that was active before hiding (the pawn with the SpringArm camera, or the
	 *  GameplayCameras system host actor). Restored on exit so both camera systems work. */
	TWeakObjectPtr<AActor> SavedViewTarget;

	//  HackableInterface
	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

	// Blueprint Events sounds 
	UFUNCTION(BlueprintImplementableEvent, Category = "HidingSpot|Effects")
	void OnPlayerEnteredHiding();

	UFUNCTION(BlueprintImplementableEvent, Category = "HidingSpot|Effects")
	void OnPlayerExitedHiding();
};
