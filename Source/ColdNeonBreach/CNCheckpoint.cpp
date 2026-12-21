// Cold Neon: Breach - checkpoint volume (vertical slice build order, S0).

#include "CNCheckpoint.h"
#include "CNCheckpointSubsystem.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/ArrowComponent.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

ACNCheckpoint::ACNCheckpoint()
{
	PrimaryActorTick.bCanEverTick = false;

	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->SetBoxExtent(FVector(200.0f, 200.0f, 150.0f));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->ShapeColor = FColor(255, 140, 0);
	SetRootComponent(Trigger);

	SpawnCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("SpawnCapsule"));
	SpawnCapsule->SetupAttachment(Trigger);
	SpawnCapsule->InitCapsuleSize(42.0f, 96.0f);
	SpawnCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SpawnCapsule->SetGenerateOverlapEvents(false);
	SpawnCapsule->SetHiddenInGame(true);
	SpawnCapsule->ShapeColor = FColor(0, 200, 255);

	SpawnArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("SpawnArrow"));
	SpawnArrow->SetupAttachment(SpawnCapsule);
	SpawnArrow->ArrowColor = FColor(0, 200, 255);
	SpawnArrow->SetHiddenInGame(true);
}

void ACNCheckpoint::BeginPlay()
{
	Super::BeginPlay();
	Trigger->OnComponentBeginOverlap.AddUniqueDynamic(this, &ACNCheckpoint::HandleBeginOverlap);
}

FTransform ACNCheckpoint::GetSpawnTransform() const
{
	// Yaw only: a tilted capsule in the editor must not spawn a tilted player.
	const FRotator Yaw(0.0f, SpawnCapsule->GetComponentRotation().Yaw, 0.0f);
	return FTransform(Yaw, SpawnCapsule->GetComponentLocation());
}

TArray<FString> ACNCheckpoint::GetLevelPackageNames() const
{
	TArray<FString> Names;
	for (const TSoftObjectPtr<UWorld>& Level : LevelsToLoad)
	{
		// In PIE the soft path is fixed up to "/Game/.../UEDPIE_0_L_Zone"; the subsystem compares
		// against streaming package names with the PIE prefix removed, so strip it here too.
		const FString PackageName = UWorld::RemovePIEPrefix(Level.ToSoftObjectPath().GetLongPackageName());
		if (!PackageName.IsEmpty())
		{
			Names.AddUnique(PackageName);
		}
	}
	return Names;
}

void ACNCheckpoint::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled()) return;

	if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		Checkpoints->ActivateCheckpoint(this);
	}
}
