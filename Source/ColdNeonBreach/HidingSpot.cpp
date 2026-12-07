// Fill out your copyright notice in the Description page of Project Settings.


#include "HidingSpot.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Sight.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"

AHidingSpot::AHidingSpot()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	SpotMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SpotMesh"));
	SpotMesh->SetupAttachment(RootComponent);
	SpotMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	PeekCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("PeekCamera"));
	PeekCamera->SetupAttachment(RootComponent);
	PeekCamera->SetRelativeLocation(FVector(0.0f, 0.0f, 120.0f));

	ExitPoint = CreateDefaultSubobject<USceneComponent>(TEXT("ExitPoint"));
	ExitPoint->SetupAttachment(RootComponent);
	ExitPoint->SetRelativeLocation(FVector(120.0f, 0.0f, 95.0f));
}

void AHidingSpot::Interact_Implementation(AActor* Caller)
{
	if (!Caller) return;

	UBiometricsComponent* BioComp = Caller->FindComponentByClass<UBiometricsComponent>();
	UTacticalComponent* TacticalComp = Caller->FindComponentByClass<UTacticalComponent>();
	UAIPerceptionStimuliSourceComponent* StimuliSource = Caller->FindComponentByClass<UAIPerceptionStimuliSourceComponent>();
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Caller->GetRootComponent());

	if (!BioComp || !PC) return;

	// case 1 player outside of the hideout
	if (OccupantActor == nullptr)
	{
		OccupantActor = Caller;
		SavedPlayerZ = Caller->GetActorLocation().Z;
		BioComp->bIsHiding = true;
		BioComp->HidingTime = 0.0f;

		if (TacticalComp)
		{
			TacticalComp->SetActiveHidingSpot(this);
		}

		// ai sight off
		if (StimuliSource)
		{
			StimuliSource->UnregisterFromSense(UAISense_Sight::StaticClass());
		}

		// hide players 
		Caller->SetActorHiddenInGame(true);
		if (RootPrim)
		{
			RootPrim->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			RootPrim->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		}

		// camera transaction to hide (remember what was rendering, see SavedViewTarget)
		SavedViewTarget = PC->GetViewTarget();
		PC->SetViewTargetWithBlend(this, CameraBlendTime, VTBlend_Cubic);

		OnPlayerEnteredHiding();
	}
	// player already insdie
	else if (OccupantActor == Caller)
	{
		OccupantActor = nullptr;
		BioComp->bIsHiding = false;
		BioComp->StopHoldingBreath();

		if (TacticalComp)
		{
			TacticalComp->SetActiveHidingSpot(nullptr);
		}
		if (RootPrim)
		{
			RootPrim->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			RootPrim->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		}

		FVector SafeExitLocation = ExitPoint->GetComponentLocation();
		SafeExitLocation.Z = FMath::Max(SafeExitLocation.Z, SavedPlayerZ + 2.0f);

		// transfer player to exit point
		Caller->SetActorLocationAndRotation(SafeExitLocation, ExitPoint->GetComponentRotation(), false, nullptr, ETeleportType::TeleportPhysics);
		Caller->SetActorHiddenInGame(false);

		// ai enable sight
		if (StimuliSource)
		{
			StimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
		}

		// camera back to whatever was active before hiding (fallback: the player pawn)
		AActor* ReturnViewTarget = SavedViewTarget.IsValid() ? SavedViewTarget.Get() : Caller;
		SavedViewTarget.Reset();
		PC->SetViewTargetWithBlend(ReturnViewTarget, CameraBlendTime, VTBlend_Cubic);

		OnPlayerExitedHiding();
	}
}

FText AHidingSpot::GetInteractionPrompt_Implementation() const
{
	return (OccupantActor != nullptr) ? ExitPromptText : EnterPromptText;
}

