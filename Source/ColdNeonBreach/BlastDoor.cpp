// Fill out your copyright notice in the Description page of Project Settings.


#include "BlastDoor.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"

ABlastDoor::ABlastDoor()
{
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	DoorFrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorFrameMesh"));
	DoorFrameMesh->SetupAttachment(RootComponent);
	DoorFrameMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	DoorPanelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorPanelMesh"));
	DoorPanelMesh->SetupAttachment(RootComponent);
	DoorPanelMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void ABlastDoor::BeginPlay()
{
	Super::BeginPlay();
	ClosedRelativeLocation = DoorPanelMesh->GetRelativeLocation();
}

void ABlastDoor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// of door unlocked transform the door OpenMoveOffset
	if (bIsUnlocked)
	{
		const FVector TargetLocation = ClosedRelativeLocation + OpenMoveOffset;
		const FVector CurrentLocation = DoorPanelMesh->GetRelativeLocation();

		if (!CurrentLocation.Equals(TargetLocation, 0.5f))
		{
			const FVector NewLocation = FMath::VInterpTo(CurrentLocation, TargetLocation, DeltaTime, OpenInterpSpeed);
			DoorPanelMesh->SetRelativeLocation(NewLocation);
		}
	}
}

void ABlastDoor::RegisterTerminalHacked()
{
	if (bIsUnlocked) return;

	TerminalsHacked++;

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.5f, FColor::Cyan,
			FString::Printf(TEXT("SECURITY GATE: Node Override %d / %d"), TerminalsHacked, RequiredTerminals));
	}

	if (TerminalsHacked >= RequiredTerminals)
	{
		ForceUnlock();
	}
}

void ABlastDoor::ForceUnlock()
{
	if (bIsUnlocked) return;

	bIsUnlocked = true;
	if (DoorPanelMesh)
	{
		DoorPanelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	OnDoorUnlocked();

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Green, TEXT("BLAST DOOR UNLOCKED! PATH CLEAR."));
	}
}

void ABlastDoor::Interact_Implementation(AActor* Caller)
{
	if (!bIsUnlocked && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.5f, FColor::Red,
			FString::Printf(TEXT("ACCESS DENIED: Override %d more Terminal(s)!"), RequiredTerminals - TerminalsHacked));
	}
}

FText ABlastDoor::GetInteractionPrompt_Implementation() const
{
	if (bIsUnlocked)
	{
		return FText::FromString(TEXT("SECURITY GATE [UNLOCKED]"));
	}

	return FText::FromString(FString::Printf(TEXT("LOCKED [NODES: %d/%d]"), TerminalsHacked, RequiredTerminals));
}

