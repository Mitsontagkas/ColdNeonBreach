// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNConstrainedProp.generated.h"

class UStaticMeshComponent;
class UPhysicsConstraintComponent;

/** Constraint setups used in the level (Tier 1 #6). Custom = keep whatever is set in the Details panel. */
UENUM(BlueprintType)
enum class ECNConstrainedPropType : uint8
{
	Custom,
	/** Ball joint: swings in a cone (Swing1 + Swing2 limited), no twist. Add a light under BodyMesh for moving shadows. */
	SwingingLamp,
	/** One-axis hinge around the constraint's Y axis (Swing2 limited). */
	HangingSign,
	/** Vertical hinge around the constraint's Z axis (Swing1 limited) + a breakable "chain" constraint that keeps it shut. */
	ChainedDoor
};

/**
 * A static anchor and a simulated body joined by a UPhysicsConstraintComponent (Tier 1 #6, Physics).
 *
 * - The hinge/pivot is wherever HingeConstraint sits in the Blueprint viewport; its axes define the limits
 *   (X = Twist, Z = Swing1, Y = Swing2).
 * - Bullets (UTacticalComponent::FireWeapon impulse) and EMP decoys (radial impulse) push the body.
 * - Hard impacts of the body report a noise to AI hearing (e.g. a sign banging against a wall).
 * - ChainedDoor: ChainConstraint (placed at the free edge of the door) holds it nearly shut. Shooting near the
 *   chain or an EMP pulse breaks it: the door swings open (new route) and the break is loud.
 *
 * Make one Blueprint child per prop (BP_CN_SwingingLamp, BP_CN_HangingSign, BP_CN_ChainedDoor) and assign meshes there.
 */
UCLASS(Blueprintable)
class COLDNEONBREACH_API ACNConstrainedProp : public AActor
{
	GENERATED_BODY()

public:
	ACNConstrainedProp();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Static mount (ceiling hook, sign bracket, door frame). Can be left without a mesh: the joint then anchors to the world. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Components")
	TObjectPtr<UStaticMeshComponent> AnchorMesh;

	/** The simulated part (lamp, sign, door leaf). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Components")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	/** Main joint between AnchorMesh and BodyMesh. Its location is the pivot. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Components")
	TObjectPtr<UPhysicsConstraintComponent> HingeConstraint;

	/** ChainedDoor only: short linear limit at the free edge of the door. Unused (not connected) for other types. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Components")
	TObjectPtr<UPhysicsConstraintComponent> ChainConstraint;

	/** Applies the matching limits to HingeConstraint/ChainConstraint on construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop")
	ECNConstrainedPropType PropType = ECNConstrainedPropType::SwingingLamp;

	/** Swing limit in degrees used by the preset (lamp cone, sign swing, door opening each way). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop", meta = (ClampMin = "0", ClampMax = "175", EditCondition = "PropType != ECNConstrainedPropType::Custom"))
	float SwingLimitDegrees = 40.0f;

	/** Angular damping on BodyMesh (higher = settles faster). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop", meta = (ClampMin = "0"))
	float BodyAngularDamping = 0.3f;

	// --- Impact noise (AI hearing) ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Noise")
	bool bMakesImpactNoise = true;

	/** Minimum NormalImpulse (kg*cm/s) of a body hit that counts as a noisy impact. Log LogCNPhysics Verbose shows the values. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Noise", meta = (ClampMin = "0", EditCondition = "bMakesImpactNoise"))
	float ImpactNoiseImpulseThreshold = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Noise", meta = (ClampMin = "0", EditCondition = "bMakesImpactNoise"))
	float ImpactNoiseLoudness = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Noise", meta = (ClampMin = "0", EditCondition = "bMakesImpactNoise"))
	float ImpactNoiseRange = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Noise", meta = (ClampMin = "0", EditCondition = "bMakesImpactNoise"))
	float ImpactNoiseCooldown = 1.0f;

	// --- Chain (ChainedDoor) ---

	/** Linear slack of the chain in cm (how far the door can rattle open while chained). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float ChainSlack = 5.0f;

	/** Weapon damage the chain takes before it snaps (WeaponDamage is 35 per shot by default). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float ChainHealth = 60.0f;

	/** Shots only damage the chain if they land this close to ChainConstraint (cm). 0 = anywhere on the prop. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float ChainHitRadius = 60.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	bool bEMPBreaksChain = true;

	/** Speed (cm/s) the free edge of the door is kicked with when the chain snaps. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float BreakOpenSpeed = 250.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float ChainBreakNoiseLoudness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constrained Prop|Chain", meta = (ClampMin = "0", EditCondition = "PropType == ECNConstrainedPropType::ChainedDoor"))
	float ChainBreakNoiseRange = 1800.0f;

	/** Snaps the chain (ChainedDoor only) and pushes the door away from FromLocation. */
	UFUNCTION(BlueprintCallable, Category = "Constrained Prop")
	void BreakChain(FVector FromLocation, APawn* Breaker = nullptr);

	UFUNCTION(BlueprintPure, Category = "Constrained Prop")
	bool IsChainBroken() const { return bChainBroken; }

	/** Called by AEMPDecoy::Detonate for every prop inside its radius (the physics push is applied by the decoy). */
	void ReceiveEMPPulse(const FVector& Origin, APawn* EMPInstigator);

	/** For sound/VFX in the Blueprint child. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Constrained Prop|Events")
	void OnChainBroken();

	/** For impact sounds in the Blueprint child. Fired for every noisy impact. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Constrained Prop|Events")
	void OnPropImpact(float ImpulseStrength, FVector ImpactPoint);

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnBodyHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	void ApplyPreset();
	void ReportPropNoise(const FVector& Location, float Loudness, float Range, FName Tag);

	bool bChainBroken = false;
	float LastImpactNoiseTime = -1000.0f;

	/** Last player/pawn that shot or EMP'd this prop; used as the noise instigator for AI hearing. */
	TWeakObjectPtr<APawn> LastInstigatorPawn;
};
