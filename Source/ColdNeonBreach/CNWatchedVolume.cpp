// Cold Neon: Breach - Watched (public, social stealth) area (vertical slice build order, S1).

#include "CNWatchedVolume.h"
#include "Components/BoxComponent.h"
#include "Components/ArrowComponent.h"

ACNWatchedVolume::ACNWatchedVolume()
{
	PrimaryActorTick.bCanEverTick = false;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(500.0f, 500.0f, 250.0f));
	Area->SetCollisionProfileName(TEXT("Trigger"));
	Area->SetGenerateOverlapEvents(true);
	Area->SetCanEverAffectNavigation(false);
	Area->ShapeColor = FColor(0, 220, 255);
	SetRootComponent(Area);

	FlowArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("FlowArrow"));
	FlowArrow->SetupAttachment(Area);
	FlowArrow->ArrowColor = FColor(0, 220, 255);
	FlowArrow->ArrowSize = 3.0f;
	FlowArrow->SetHiddenInGame(true);
}

FVector ACNWatchedVolume::GetFlowDirection() const
{
	return FlowArrow ? FlowArrow->GetForwardVector().GetSafeNormal2D() : FVector::ZeroVector;
}
