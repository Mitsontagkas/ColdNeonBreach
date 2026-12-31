// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EMPDecoy.generated.h"

class USphereComponent;
class UStaticMeshComponent;

/**
 * Thrown EMP decoy (Tier 1 #6, Physics).
 *
 * The decoy is a Chaos rigid body: the root sphere simulates physics with CCD enabled, so a
 * small (12 cm), fast (~1200 uu/s) body cannot tunnel through thin walls, railings or doors.
 * Bounce and friction come from the Physical Material on the sphere (PM_Rubber, set in
 * BP_EMPDecoy > SphereComp > Collision > Phys Material Override), not from code.
 *
 * Flow: launched in BeginPlay -> first impact arms a short fuse -> Detonate() reports the noise
 * to AI hearing, EMP-stuns nearby HealthComponents, pushes simulating bodies with a radial
 * impulse and notifies ACNConstrainedProp actors (e.g. breaks a chained door).
 */
UCLASS()
class COLDNEONBREACH_API AEMPDecoy : public AActor
{
	GENERATED_BODY()

public:
	AEMPDecoy();

protected:
	virtual void BeginPlay() override;

	bool bHasDetonated = false;
	bool bFuseArmed = false;

	FTimerHandle FuseTimerHandle;
	FTimerHandle SafetyFuseTimerHandle;
	FTimerHandle PawnCollisionTimerHandle;

	UFUNCTION()
	void OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	/** Turns Pawn collision back on once the decoy has left the thrower's capsule. */
	void EnablePawnCollision();

	/** Physics push + constrained-prop notification inside EMPRadius. */
	void ApplyEMPPhysicsPulse(const FVector& Origin);

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	USphereComponent* CollisionComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EMP|Components")
	UStaticMeshComponent* MeshComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings")
	float NoiseLoudness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings")
	float NoiseMaxRange = 2000.0f;

	/** Launch speed along the spawn rotation (cm/s). UTacticalComponent::ThrowEMP also uses it to aim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Physics", meta = (ClampMin = "0"))
	float LaunchSpeed = 1200.0f;

	/** Seconds between the first impact and detonation, so the decoy can bounce/roll first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Physics", meta = (ClampMin = "0"))
	float FuseTimeAfterImpact = 1.2f;

	/** Detonates anyway after this long, even if it never touched anything. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Physics", meta = (ClampMin = "0.1"))
	float MaxFuseTime = 5.0f;

	/** Pawn collision is ignored for this long after spawn so the decoy never hits the thrower. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Physics", meta = (ClampMin = "0"))
	float PawnCollisionDelay = 0.25f;

	/** Radius of the EMP stun and of the physics pulse. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings", meta = (ClampMin = "0"))
	float EMPRadius = 450.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Settings", meta = (ClampMin = "0"))
	float EMPStunDuration = 5.0f;

	/** Velocity change (cm/s, linear falloff) given to simulating bodies inside EMPRadius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EMP|Physics", meta = (ClampMin = "0"))
	float EMPPhysicsImpulse = 500.0f;

	/** Detonates now (also used by the fuse timers). Safe to call more than once. */
	UFUNCTION(BlueprintCallable, Category = "EMP")
	void Detonate();

	UFUNCTION(BlueprintImplementableEvent, Category = "EMP|Effects")
	void OnEMPDetonated(FVector ImpactLocation);
};
