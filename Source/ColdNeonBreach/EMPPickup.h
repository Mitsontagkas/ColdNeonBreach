// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "EMPPickup.generated.h"

class UStaticMeshComponent;

UCLASS()
class COLDNEONBREACH_API AEMPPickup : public AActor, public IHackableInterface
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	AEMPPickup();
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	UStaticMeshComponent* MeshComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings")
	int32 ChipAmount = 1;
	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;



};
