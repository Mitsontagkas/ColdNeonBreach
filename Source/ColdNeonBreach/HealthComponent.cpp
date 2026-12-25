// Fill out your copyright notice in the Description page of Project Settings.


#include "HealthComponent.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "TimerManager.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "GameFramework/CharacterMovementComponent.h"

UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	CurrentHealth = MaxHealth;
}

void UHealthComponent::ApplyTacticalDamage(float BaseDamage, FName HitBoneName, AActor* DamageCauser)
{
	if (bIsDead || BaseDamage <= 0.0f) return;

	const FString BoneStr = HitBoneName.ToString().ToLower();
	const FString WeakSpotStr = WeakSpotBoneName.ToString().ToLower();

	const bool bIsCritical = (!HitBoneName.IsNone() &&
		(HitBoneName == WeakSpotBoneName || BoneStr.Contains(WeakSpotStr) || BoneStr.Contains(TEXT("head")) || BoneStr.Contains(TEXT("core"))));

	float FinalDamage = BaseDamage;

	if (bIsCritical)
	{
		FinalDamage *= CriticalHitMultiplier;
	}
	else if (bIsArmored && !bIsStunned)
	{
		FinalDamage *= ArmorDamageMultiplier;
	}

	if (bInvulnerable)
	{
		FinalDamage = 0.0f;
	}

	CurrentHealth = FMath::Clamp(CurrentHealth - FinalDamage, 0.0f, MaxHealth);
	OnHealthChanged.Broadcast(CurrentHealth, MaxHealth, bIsCritical, HitBoneName);

	{
		const FColor MsgColor = bIsCritical ? FColor::Red : (bIsArmored && !bIsStunned ? FColor::Silver : FColor::Orange);
		const TCHAR* HitType = bInvulnerable ? TEXT("IMMUNE") : bIsCritical ? TEXT("CRITICAL WEAK-SPOT HIT") : (bIsArmored && !bIsStunned ? TEXT("ARMOR DEFLECTED") : TEXT("BODY HIT"));
		const FString Msg = FString::Printf(TEXT("%s: %s [Bone: %s] -%.0f HP (%.0f/%.0f)"),
			*GetNameSafe(GetOwner()), HitType, *HitBoneName.ToString(), FinalDamage, CurrentHealth, MaxHealth);
		UE_LOG(LogCNCombat, Log, TEXT("%s"), *Msg);
		UCNMessageSubsystem::SendDebug(this, Msg, MsgColor, 2.5f);
	}

	// deathcheck + auto Ragdoll Physics 
	if (CurrentHealth <= 0.0f)
	{
		bIsDead = true;
		GetWorld()->GetTimerManager().ClearTimer(StunTimerHandle);

		if (AActor* Owner = GetOwner())
		{
			// stop ai
			if (APawn* OwnerPawn = Cast<APawn>(Owner))
			{
				if (AAIController* AICon = Cast<AAIController>(OwnerPawn->GetController()))
				{
					AICon->StopMovement();
					if (AICon->GetBrainComponent())
					{
						AICon->GetBrainComponent()->StopLogic(TEXT("Dead"));
					}
				}
			}

			// enable Ragdoll Physics in Skeletal Mesh if Character!
			if (ACharacter* OwnerChar = Cast<ACharacter>(Owner))
			{
				StartRagdoll(OwnerChar);
			}
		}

		OnEntityDied.Broadcast(DamageCauser);
		return;
	}

	OnEntityDamaged.Broadcast(DamageCauser);
}

void UHealthComponent::StartRagdoll(ACharacter* OwnerChar)
{
	if (!OwnerChar) return;

	// CMC must stop: with the capsule's collision off it would keep "falling" through the floor
	// and keep moving the mesh's attach parent under the simulating bodies.
	if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
		MoveComp->SetComponentTickEnabled(false);
	}

	if (UCapsuleComponent* Capsule = OwnerChar->GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	USkeletalMeshComponent* Mesh = OwnerChar->GetMesh();
	if (!Mesh) return;

	Mesh->SetCollisionProfileName(TEXT("Ragdoll"));
	Mesh->SetSimulatePhysics(true);

	// Damp every body, not just the root (UPrimitiveComponent::SetLinearDamping only touches the root body).
	for (FBodyInstance* Body : Mesh->Bodies)
	{
		if (Body)
		{
			Body->LinearDamping = RagdollLinearDamping;
			Body->AngularDamping = RagdollAngularDamping;
			Body->UpdateDampingProperties();
		}
	}
	Mesh->WakeAllRigidBodies();

	if (RagdollSettleTime > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(RagdollSettleTimerHandle, this, &UHealthComponent::SettleRagdoll, RagdollSettleTime, false);
	}
}

void UHealthComponent::SettleRagdoll()
{
	const ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* Mesh = OwnerChar ? OwnerChar->GetMesh() : nullptr;
	if (!Mesh || !Mesh->IsSimulatingPhysics()) return;

	// Keep simulating (turning it off would snap the mesh back to the anim pose), but kill all motion,
	// pin it with heavy damping so contacts between overlapping bodies cannot wake it into jitter, and sleep it.
	for (FBodyInstance* Body : Mesh->Bodies)
	{
		if (Body)
		{
			Body->LinearDamping = RagdollSettledDamping;
			Body->AngularDamping = RagdollSettledDamping;
			Body->UpdateDampingProperties();
		}
	}
	Mesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
	Mesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Mesh->PutAllRigidBodiesToSleep();

	UE_LOG(LogCNCombat, Log, TEXT("%s ragdoll settled"), *GetNameSafe(GetOwner()));
}

void UHealthComponent::ApplyEMPStun(float StunDuration)
{
	if (bIsDead || !bCanBeStunnedByEMP) return;

	if (MaxEMPStunSeconds > 0.0f)
	{
		StunDuration = FMath::Min(StunDuration, MaxEMPStunSeconds);
	}

	bIsStunned = true;
	OnEMPStunChanged.Broadcast(true);

	if (AActor* Owner = GetOwner())
	{
		if (UFunction* StopScanFunc = Owner->FindFunction(FName("StopScanner")))
		{
			Owner->ProcessEvent(StopScanFunc, nullptr);
		}

		if (APawn* OwnerPawn = Cast<APawn>(Owner))
		{
			if (AAIController* AICon = Cast<AAIController>(OwnerPawn->GetController()))
			{
				AICon->StopMovement();
			}
		}

		if (ACharacter* OwnerChar = Cast<ACharacter>(Owner))
		{
			if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
			{
				MoveComp->StopMovementImmediately();
				MoveComp->DisableMovement();
			}
		}
	}

	{
		const FString Msg = FString::Printf(TEXT("EMP OVERLOAD: %s immobilized for %.1fs"), *GetNameSafe(GetOwner()), StunDuration);
		UE_LOG(LogCNCombat, Log, TEXT("%s"), *Msg);
		UCNMessageSubsystem::SendDebug(this, Msg, FColor::Cyan, 3.5f);
	}

	GetWorld()->GetTimerManager().SetTimer(StunTimerHandle, this, &UHealthComponent::EndEMPStun, StunDuration, false);
}

void UHealthComponent::EndEMPStun()
{
	if (bIsDead) return;
	bIsStunned = false;
	OnEMPStunChanged.Broadcast(false);

	if (ACharacter* OwnerChar = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
	}

	{
		const FString Msg = FString::Printf(TEXT("%s rebooted from EMP"), *GetNameSafe(GetOwner()));
		UE_LOG(LogCNCombat, Log, TEXT("%s"), *Msg);
		UCNMessageSubsystem::SendDebug(this, Msg, FColor::Yellow, 2.5f);
	}
}

