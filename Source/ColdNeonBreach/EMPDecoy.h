// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EMPDecoy.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;

UCLASS()
class COLDNEONBREACH_API AEMPDecoy : public AActor
{
	GENERATED_BODY()

public:
	AEMPDecoy();

protected:
	virtual void BeginPlay() override;

	bool bHasDetonated = false;

	UFUNCTION()
	void OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	USphereComponent* CollisionComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	UStaticMeshComponent* MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	UProjectileMovementComponent* ProjectileMovement;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings")
	float NoiseLoudness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings")
	float NoiseMaxRange = 2000.0f;

	UFUNCTION(BlueprintImplementableEvent, Category = "EMP|Effects")
	void OnEMPDetonated(FVector ImpactLocation);
};
