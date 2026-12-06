// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "BlastDoor.generated.h"

class USceneComponent;
class UStaticMeshComponent;

UCLASS()
class COLDNEONBREACH_API ABlastDoor : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ABlastDoor();

protected:
	virtual void BeginPlay() override;
	FVector ClosedRelativeLocation;

public:
	virtual void Tick(float DeltaTime) override;

	// --- COMPONENTS ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BlastDoor|Components")
	USceneComponent* SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BlastDoor|Components")
	UStaticMeshComponent* DoorFrameMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BlastDoor|Components")
	UStaticMeshComponent* DoorPanelMesh;

	// --- яухлисеис поятас ---
	// how many terminals must be hacked to oepn the door
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BlastDoor|Objective")
	int32 RequiredTerminals = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BlastDoor|Objective")
	int32 TerminalsHacked = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BlastDoor|Objective")
	bool bIsUnlocked = false;

	// direction and distance where the DoorPanelMesh will move when it opens (e.g., Z=320 for opening upwards)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BlastDoor|Movement")
	FVector OpenMoveOffset = FVector(0.0f, 0.0f, 320.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "BlastDoor|Movement")
	float OpenInterpSpeed = 2.5f;

	// It is called by every connected ATerminal as soon as the Minigame is completed.
	UFUNCTION(BlueprintCallable, Category = "BlastDoor|Actions")
	void RegisterTerminalHacked();

	// Single unlock path: used by RegisterTerminalHacked and by the non-shipping UnlockAllDoors cheat.
	UFUNCTION(BlueprintCallable, Category = "BlastDoor|Actions")
	void ForceUnlock();

	// Blueprint Event for open sound or ghange color from red to green
	UFUNCTION(BlueprintImplementableEvent, Category = "BlastDoor|Events")
	void OnDoorUnlocked();

	// HackableInterface when you look the door
	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;
};
