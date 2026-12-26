// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnHealthChangedSignature, float, CurrentHealth, float, MaxHealth, bool, bWasCriticalHit, FName, HitBone);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEntityDiedSignature, AActor*, Killer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEMPStunChangedSignature, bool, bIsStunned);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEntityDamagedSignature, AActor*, DamageCauser);

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class COLDNEONBREACH_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHealthComponent();

protected:
	virtual void BeginPlay() override;
	FTimerHandle StunTimerHandle;
	void EndEMPStun();

	// --- death ragdoll ---
	FTimerHandle RagdollSettleTimerHandle;
	/** Turns the owning Character into a damped ragdoll: CMC off, capsule off, mesh simulating. */
	void StartRagdoll(class ACharacter* OwnerChar);
	/** Called RagdollSettleTime after death: puts the bodies to sleep and pins them with heavy damping. */
	void SettleRagdoll();

public:
	// --- life&armor ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Health")
	float MaxHealth = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Health")
	float CurrentHealth = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Health")
	bool bIsDead = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Armor")
	bool bIsArmored = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Armor")
	float ArmorDamageMultiplier = 0.25f;

	/** Hits land (and are answered) but never take health away: the Goliath cannot be killed (GDD 4.3). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Armor")
	bool bInvulnerable = false;

	// reg coliss 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|RegionalDamage")
	FName WeakSpotBoneName = FName("head");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|RegionalDamage")
	float CriticalHitMultiplier = 2.5f;

	// emp stun
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|EMP")
	bool bCanBeStunnedByEMP = true;

	/** Longest EMP stun this unit takes. 0 = the full duration of the EMP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|EMP", meta = (ClampMin = "0.0", Units = "s"))
	float MaxEMPStunSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|EMP")
	bool bIsStunned = false;

	// --- death ragdoll ---
	/** Linear damping on every ragdoll body while it falls (stops sliding). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Ragdoll", meta = (ClampMin = "0.0"))
	float RagdollLinearDamping = 0.5f;

	/** Angular damping on every ragdoll body while it falls (stops limbs spinning/jittering). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Ragdoll", meta = (ClampMin = "0.0"))
	float RagdollAngularDamping = 3.0f;

	/** Seconds after death before the ragdoll is put to sleep and pinned. 0 = never settle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Ragdoll", meta = (ClampMin = "0.0"))
	float RagdollSettleTime = 3.0f;

	/** Damping applied at settle time so the sleeping ragdoll cannot be woken back into jitter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Ragdoll", meta = (ClampMin = "0.0"))
	float RagdollSettledDamping = 100.0f;

	// --- DELEGATES ---
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnHealthChangedSignature OnHealthChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnEntityDiedSignature OnEntityDied;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnEMPStunChangedSignature OnEMPStunChanged;

	/** Took damage and survived it (a killing hit only fires OnEntityDied). */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnEntityDamagedSignature OnEntityDamaged;

	UFUNCTION(BlueprintCallable, Category = "Combat|Actions")
	void ApplyTacticalDamage(float BaseDamage, FName HitBoneName, AActor* DamageCauser);

	UFUNCTION(BlueprintCallable, Category = "Combat|Actions")
	void ApplyEMPStun(float StunDuration = 5.0f);
};
