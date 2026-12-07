// Fill out your copyright notice in the Description page of Project Settings.


#include "BlastDoor.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonHacking"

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

	UE_LOG(LogCNHacking, Log, TEXT("%s: node override %d/%d"), *GetName(), TerminalsHacked, RequiredTerminals);
	UCNMessageSubsystem::SendHUD(this,
		FText::Format(LOCTEXT("NodeOverride", "SECURITY GATE: NODE OVERRIDE {0} / {1}"), TerminalsHacked, RequiredTerminals),
		ECNMessageSeverity::Info, 3.5f);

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

	UE_LOG(LogCNHacking, Log, TEXT("%s unlocked"), *GetName());
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("DoorUnlocked", "BLAST DOOR UNLOCKED. PATH CLEAR."), ECNMessageSeverity::Success, 4.0f);
}

void ABlastDoor::Interact_Implementation(AActor* Caller)
{
	if (!bIsUnlocked)
	{
		UCNMessageSubsystem::SendHUD(this,
			FText::Format(LOCTEXT("AccessDenied", "ACCESS DENIED: OVERRIDE {0} MORE TERMINAL(S)"), RequiredTerminals - TerminalsHacked),
			ECNMessageSeverity::Warning, 2.5f);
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

#undef LOCTEXT_NAMESPACE
