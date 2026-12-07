#include "EMPPickup.h"
#include "TacticalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonGadgets"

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

		UE_LOG(LogCNGadgets, Log, TEXT("%s picked up %d EMP chip(s), total %d"), *GetNameSafe(Caller), ChipAmount, TacticalComp->EMPChips);
		UCNMessageSubsystem::SendHUD(this,
			FText::Format(LOCTEXT("EMPPickedUp", "EMP CHIP ACQUIRED (+{0}). TOTAL: {1}"), ChipAmount, TacticalComp->EMPChips),
			ECNMessageSeverity::Success, 2.5f);

		Destroy();
	}
}

FText AEMPPickup::GetInteractionPrompt_Implementation() const
{
	return FText::FromString(TEXT("PICK UP EMP CHIP"));
}

#undef LOCTEXT_NAMESPACE
