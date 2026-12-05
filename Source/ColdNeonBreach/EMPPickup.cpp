#include "EMPPickup.h"
#include "TacticalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"

AEMPPickup::AEMPPickup()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	RootComponent = MeshComp;
	MeshComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void AEMPPickup::Interact_Implementation(AActor* Caller)
{
	if (!Caller) return;

	if (UTacticalComponent* TacticalComp = Caller->FindComponentByClass<UTacticalComponent>())
	{
		TacticalComp->AddEMPChip(ChipAmount);

		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Green,
				FString::Printf(TEXT("EMP ADDED! Total EMPs: %d"), TacticalComp->EMPChips));
		}

		Destroy();
	}
}

FText AEMPPickup::GetInteractionPrompt_Implementation() const
{
	return FText::FromString(TEXT("PICK UP EMP CHIP"));
}