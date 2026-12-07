// Fill out your copyright notice in the Description page of Project Settings.


#include "EMPDecoy.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "HealthComponent.h"
#include "EngineUtils.h"


// Sets default values
AEMPDecoy::AEMPDecoy()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;
	// 1. (Root)
	CollisionComp = CreateDefaultSubobject<USphereComponent>(TEXT("SphereComp"));
	CollisionComp->InitSphereRadius(12.0f);
	CollisionComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	CollisionComp->SetNotifyRigidBodyCollision(true); // Ενεργοποιεί τα Hit Events
	RootComponent = CollisionComp;

	// 2. 3D Mesh
	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 3. (Projectile)
	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileComp"));
	ProjectileMovement->UpdatedComponent = CollisionComp;
	ProjectileMovement->InitialSpeed = 1200.0f;
	ProjectileMovement->MaxSpeed = 1200.0f;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bShouldBounce = true;
	ProjectileMovement->Bounciness = 0.25f;
	ProjectileMovement->ProjectileGravityScale = 1.0f;
}

// Called when the game starts or when spawned
void AEMPDecoy::BeginPlay()
{
	Super::BeginPlay();
	CollisionComp->OnComponentHit.AddDynamic(this, &AEMPDecoy::OnProjectileHit);
}

void AEMPDecoy::OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	if (bHasDetonated || OtherActor == GetInstigator()) return;

	bHasDetonated = true;

	// AI Hearing System
	UAISense_Hearing::ReportNoiseEvent(
		GetWorld(),
		GetActorLocation(),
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
				const float Dist = FVector::Dist(GetActorLocation(), Candidate->GetActorLocation());
				if (Dist <= 450.0f)
				{
					HealthComp->ApplyEMPStun(5.0f);
				}
			}
		}
	}
	UE_LOG(LogCNGadgets, Log, TEXT("%s detonated at %s (noise range %.0f)"), *GetName(), *GetActorLocation().ToCompactString(), NoiseMaxRange);
	UCNMessageSubsystem::SendDebug(this, TEXT("EMP DECOY: signal emitted, AI alerted"), FColor::Cyan, 3.0f);

	OnEMPDetonated(GetActorLocation());

	SetLifeSpan(3.0f);
}



