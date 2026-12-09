// Fill out your copyright notice in the Description page of Project Settings.


#include "CNConstrainedProp.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AISense_Hearing.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonPhysics"

ACNConstrainedProp::ACNConstrainedProp()
{
	PrimaryActorTick.bCanEverTick = false;

	// Static mount, does not simulate.
	AnchorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AnchorMesh"));
	AnchorMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	RootComponent = AnchorMesh;

	// Simulated body.
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootComponent);
	BodyMesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	BodyMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore); // no camera pops when it swings near the player
	BodyMesh->SetSimulatePhysics(true);
	BodyMesh->SetNotifyRigidBodyCollision(true); // impact noise

	HingeConstraint = CreateDefaultSubobject<UPhysicsConstraintComponent>(TEXT("HingeConstraint"));
	HingeConstraint->SetupAttachment(RootComponent);
	HingeConstraint->ConstraintInstance.ProfileInstance.bDisableCollision = true; // anchor and body may overlap at the pivot

	ChainConstraint = CreateDefaultSubobject<UPhysicsConstraintComponent>(TEXT("ChainConstraint"));
	ChainConstraint->SetupAttachment(RootComponent);
	ChainConstraint->ConstraintInstance.ProfileInstance.bDisableCollision = true;
}

void ACNConstrainedProp::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPreset();
}

void ACNConstrainedProp::ApplyPreset()
{
	if (BodyMesh)
	{
		BodyMesh->SetAngularDamping(BodyAngularDamping);
	}

	if (!HingeConstraint || PropType == ECNConstrainedPropType::Custom)
	{
		return;
	}

	// Body stays attached at the pivot for every preset.
	HingeConstraint->SetLinearXLimit(ELinearConstraintMotion::LCM_Locked, 0.0f);
	HingeConstraint->SetLinearYLimit(ELinearConstraintMotion::LCM_Locked, 0.0f);
	HingeConstraint->SetLinearZLimit(ELinearConstraintMotion::LCM_Locked, 0.0f);

	switch (PropType)
	{
	case ECNConstrainedPropType::SwingingLamp:
		HingeConstraint->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Limited, SwingLimitDegrees);
		HingeConstraint->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Limited, SwingLimitDegrees);
		HingeConstraint->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Locked, 0.0f);
		break;

	case ECNConstrainedPropType::HangingSign:
		HingeConstraint->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Locked, 0.0f);
		HingeConstraint->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Limited, SwingLimitDegrees);
		HingeConstraint->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Locked, 0.0f);
		break;

	case ECNConstrainedPropType::ChainedDoor:
		HingeConstraint->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Limited, SwingLimitDegrees);
		HingeConstraint->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Locked, 0.0f);
		HingeConstraint->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Locked, 0.0f);

		if (ChainConstraint)
		{
			// The chain only limits distance at the free edge; rotation is left to the hinge.
			ChainConstraint->SetLinearXLimit(ELinearConstraintMotion::LCM_Limited, ChainSlack);
			ChainConstraint->SetLinearYLimit(ELinearConstraintMotion::LCM_Limited, ChainSlack);
			ChainConstraint->SetLinearZLimit(ELinearConstraintMotion::LCM_Limited, ChainSlack);
			ChainConstraint->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Free, 0.0f);
			ChainConstraint->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Free, 0.0f);
			ChainConstraint->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Free, 0.0f);
		}
		break;

	default:
		break;
	}
}

void ACNConstrainedProp::BeginPlay()
{
	Super::BeginPlay();

	ApplyPreset();

	// Joint frames are taken from each constraint component's world transform at this point.
	HingeConstraint->SetConstrainedComponents(AnchorMesh, NAME_None, BodyMesh, NAME_None);

	if (PropType == ECNConstrainedPropType::ChainedDoor)
	{
		ChainConstraint->SetConstrainedComponents(AnchorMesh, NAME_None, BodyMesh, NAME_None);
	}
	else
	{
		bChainBroken = true; // nothing to break
	}

	BodyMesh->OnComponentHit.AddDynamic(this, &ACNConstrainedProp::OnBodyHit);
	// Grace period: the body settling on its joint at level start must not alert the AI.
	LastImpactNoiseTime = GetWorld()->GetTimeSeconds();

	UE_LOG(LogCNPhysics, Verbose, TEXT("%s ready (type %d, swing %.0f deg)"), *GetName(), static_cast<int32>(PropType), SwingLimitDegrees);
}

float ACNConstrainedProp::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Applied = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	APawn* InstigatorPawn = EventInstigator ? EventInstigator->GetPawn() : nullptr;
	if (!InstigatorPawn)
	{
		InstigatorPawn = Cast<APawn>(DamageCauser);
	}
	if (InstigatorPawn)
	{
		LastInstigatorPawn = InstigatorPawn;
	}

	if (bChainBroken || PropType != ECNConstrainedPropType::ChainedDoor)
	{
		return Applied;
	}

	FVector HitLocation = ChainConstraint->GetComponentLocation();
	FVector FromLocation = InstigatorPawn ? InstigatorPawn->GetActorLocation() : HitLocation;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& PointEvent = static_cast<const FPointDamageEvent&>(DamageEvent);
		HitLocation = PointEvent.HitInfo.ImpactPoint;
		FromLocation = HitLocation - PointEvent.ShotDirection * 100.0f;
	}

	const float DistToChain = FVector::Dist(HitLocation, ChainConstraint->GetComponentLocation());
	if (ChainHitRadius > 0.0f && DistToChain > ChainHitRadius)
	{
		return Applied;
	}

	ChainHealth -= DamageAmount;
	UE_LOG(LogCNPhysics, Log, TEXT("%s chain hit for %.0f, %.0f left"), *GetName(), DamageAmount, FMath::Max(0.0f, ChainHealth));

	if (ChainHealth <= 0.0f)
	{
		BreakChain(FromLocation, InstigatorPawn);
	}

	return DamageAmount;
}

void ACNConstrainedProp::ReceiveEMPPulse(const FVector& Origin, APawn* EMPInstigator)
{
	if (EMPInstigator)
	{
		LastInstigatorPawn = EMPInstigator;
	}

	if (bEMPBreaksChain && !bChainBroken && PropType == ECNConstrainedPropType::ChainedDoor)
	{
		BreakChain(Origin, EMPInstigator);
	}
}

void ACNConstrainedProp::BreakChain(FVector FromLocation, APawn* Breaker)
{
	if (bChainBroken || PropType != ECNConstrainedPropType::ChainedDoor) return;
	bChainBroken = true;

	if (Breaker)
	{
		LastInstigatorPawn = Breaker;
	}

	const FVector ChainLocation = ChainConstraint->GetComponentLocation();
	ChainConstraint->BreakConstraint();

	// Kick the free edge away from whatever broke it so the door actually swings open.
	if (BodyMesh && BodyMesh->IsSimulatingPhysics() && BreakOpenSpeed > 0.0f)
	{
		FVector PushDir = (ChainLocation - FromLocation).GetSafeNormal2D();
		if (PushDir.IsNearlyZero())
		{
			PushDir = BodyMesh->GetRightVector();
		}
		BodyMesh->AddImpulseAtLocation(PushDir * BreakOpenSpeed * BodyMesh->GetMass(), ChainLocation);
	}

	ReportPropNoise(ChainLocation, ChainBreakNoiseLoudness, ChainBreakNoiseRange, FName("ChainBreak"));

	UE_LOG(LogCNPhysics, Log, TEXT("%s chain broken by %s"), *GetName(), *GetNameSafe(Breaker));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("ChainBroken", "CHAIN SNAPPED: NEW ROUTE OPEN (THAT WAS LOUD)"), ECNMessageSeverity::Warning, 3.0f);

	OnChainBroken();
}

void ACNConstrainedProp::OnBodyHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	// Pawns bumping into the body (player walking into a door) are not "noisy impacts".
	if (!bMakesImpactNoise || Cast<APawn>(OtherActor)) return;

	const float Strength = NormalImpulse.Size();
	UE_LOG(LogCNPhysics, VeryVerbose, TEXT("%s body hit %s, impulse %.0f"), *GetName(), *GetNameSafe(OtherActor), Strength);

	if (Strength < ImpactNoiseImpulseThreshold) return;

	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastImpactNoiseTime < ImpactNoiseCooldown) return;
	LastImpactNoiseTime = Now;

	UE_LOG(LogCNPhysics, Verbose, TEXT("%s noisy impact (impulse %.0f)"), *GetName(), Strength);
	ReportPropNoise(Hit.ImpactPoint, ImpactNoiseLoudness, ImpactNoiseRange, FName("PropImpact"));
	OnPropImpact(Strength, Hit.ImpactPoint);
}

void ACNConstrainedProp::ReportPropNoise(const FVector& Location, float Loudness, float Range, FName Tag)
{
	// AStateAIController ignores hearing stimuli without an actor, so attribute the noise to whoever
	// disturbed the prop (falls back to the player: in this level only the player moves these props).
	APawn* NoiseInstigator = LastInstigatorPawn.Get();
	if (!NoiseInstigator)
	{
		NoiseInstigator = UGameplayStatics::GetPlayerPawn(this, 0);
	}
	if (!NoiseInstigator) return;

	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Location, Loudness, NoiseInstigator, Range, Tag);
}

#undef LOCTEXT_NAMESPACE
