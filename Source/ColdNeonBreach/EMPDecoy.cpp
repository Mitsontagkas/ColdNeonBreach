// Fill out your copyright notice in the Description page of Project Settings.


#include "EMPDecoy.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Perception/AISense_Hearing.h"
#include "CNMessageSubsystem.h"
#include "CNConstrainedProp.h"
#include "ColdNeonBreach.h"
#include "HealthComponent.h"
#include "EngineUtils.h"


AEMPDecoy::AEMPDecoy()
{
	PrimaryActorTick.bCanEverTick = false;

	// 1. Root: simulated rigid body sphere.
	CollisionComp = CreateDefaultSubobject<USphereComponent>(TEXT("SphereComp"));
	CollisionComp->InitSphereRadius(12.0f);
	CollisionComp->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	// Not a camera blocker and not a bullet sponge.
	CollisionComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionComp->SetCollisionResponseToChannel(ECC_Weapon, ECR_Ignore);
	// Ignore pawns at spawn so the throw never collides with the thrower (re-enabled after PawnCollisionDelay).
	CollisionComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	CollisionComp->SetSimulatePhysics(true);
	CollisionComp->SetNotifyRigidBodyCollision(true); // Hit events from the physics sim
	// CCD: small + fast body, would otherwise tunnel through thin geometry at low frame rates.
	CollisionComp->BodyInstance.bUseCCD = true;
	// Hand-held gadget weight; also keeps impacts on constrained props believable.
	CollisionComp->BodyInstance.SetMassOverride(0.5f, true);
	CollisionComp->SetLinearDamping(0.05f);
	CollisionComp->SetAngularDamping(0.8f); // stops endless rolling
	RootComponent = CollisionComp;

	// 2. Visual only.
	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEMPDecoy::BeginPlay()
{
	Super::BeginPlay();
	CollisionComp->OnComponentHit.AddDynamic(this, &AEMPDecoy::OnProjectileHit);

	// The thrower's velocity is left out on purpose: running sideways would pull the throw off the aim point.
	const FVector LaunchVelocity = GetActorForwardVector() * LaunchSpeed;
	CollisionComp->SetPhysicsLinearVelocity(LaunchVelocity);

	FTimerManager& TM = GetWorldTimerManager();
	if (PawnCollisionDelay > 0.0f)
	{
		TM.SetTimer(PawnCollisionTimerHandle, this, &AEMPDecoy::EnablePawnCollision, PawnCollisionDelay, false);
	}
	else
	{
		EnablePawnCollision();
	}
	TM.SetTimer(SafetyFuseTimerHandle, this, &AEMPDecoy::Detonate, MaxFuseTime, false);

	UE_LOG(LogCNGadgets, Verbose, TEXT("%s launched at %.0f uu/s (CCD on)"), *GetName(), LaunchVelocity.Size());
}

void AEMPDecoy::EnablePawnCollision()
{
	if (CollisionComp)
	{
		CollisionComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}
}

void AEMPDecoy::OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	if (bHasDetonated || bFuseArmed || OtherActor == GetInstigator()) return;

	// First real impact arms the fuse; the body keeps bouncing/rolling on its Physical Material.
	bFuseArmed = true;
	if (FuseTimeAfterImpact > 0.0f)
	{
		GetWorldTimerManager().SetTimer(FuseTimerHandle, this, &AEMPDecoy::Detonate, FuseTimeAfterImpact, false);
	}
	else
	{
		Detonate();
	}

	UE_LOG(LogCNGadgets, Verbose, TEXT("%s first impact on %s, fuse %.1fs"), *GetName(), *GetNameSafe(OtherActor), FuseTimeAfterImpact);
}

void AEMPDecoy::Detonate()
{
	if (bHasDetonated) return;
	bHasDetonated = true;

	FTimerManager& TM = GetWorldTimerManager();
	TM.ClearTimer(FuseTimerHandle);
	TM.ClearTimer(SafetyFuseTimerHandle);
	TM.ClearTimer(PawnCollisionTimerHandle);

	const FVector Origin = GetActorLocation();

	// AI Hearing System
	UAISense_Hearing::ReportNoiseEvent(
		GetWorld(),
		Origin,
		NoiseLoudness,
		GetInstigator(),
		NoiseMaxRange,
		FName("EMPDecoy")
	);

	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* Candidate = *It;
		if (Candidate && Candidate != GetInstigator())
		{
			if (UHealthComponent* HealthComp = Candidate->FindComponentByClass<UHealthComponent>())
			{
				const float Dist = FVector::Dist(Origin, Candidate->GetActorLocation());
				if (Dist <= EMPRadius)
				{
					HealthComp->ApplyEMPStun(EMPStunDuration);
				}
			}
		}
	}

	ApplyEMPPhysicsPulse(Origin);

	UE_LOG(LogCNGadgets, Log, TEXT("%s detonated at %s (noise range %.0f)"), *GetName(), *Origin.ToCompactString(), NoiseMaxRange);
	UCNMessageSubsystem::SendDebug(this, TEXT("EMP DECOY: signal emitted, AI alerted"), FColor::Cyan, 3.0f);

	OnEMPDetonated(Origin);

	SetLifeSpan(3.0f);
}

void AEMPDecoy::ApplyEMPPhysicsPulse(const FVector& Origin)
{
	if (EMPRadius <= 0.0f) return;

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EMPPhysicsPulse), false, this);
	GetWorld()->OverlapMultiByObjectType(
		Overlaps,
		Origin,
		FQuat::Identity,
		FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllDynamicObjects),
		FCollisionShape::MakeSphere(EMPRadius),
		Params);

	TSet<UPrimitiveComponent*> PushedComponents;
	TSet<ACNConstrainedProp*> NotifiedProps;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Comp = Overlap.GetComponent();
		if (Comp && Comp->IsSimulatingPhysics() && !PushedComponents.Contains(Comp))
		{
			PushedComponents.Add(Comp);
			Comp->AddRadialImpulse(Origin, EMPRadius, EMPPhysicsImpulse, ERadialImpulseFalloff::RIF_Linear, /*bVelChange*/ true);
		}

		if (ACNConstrainedProp* Prop = Cast<ACNConstrainedProp>(Overlap.GetActor()))
		{
			if (!NotifiedProps.Contains(Prop))
			{
				NotifiedProps.Add(Prop);
				Prop->ReceiveEMPPulse(Origin, GetInstigator());
			}
		}
	}

	UE_LOG(LogCNGadgets, Verbose, TEXT("%s EMP pulse pushed %d bodies, notified %d props"), *GetName(), PushedComponents.Num(), NotifiedProps.Num());
}
