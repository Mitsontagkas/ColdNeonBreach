// Cold Neon: Breach - cold area: Kaelen shivers, breathes faster and shallower, and the breath shows as vapor.

#include "CNColdVolume.h"
#include "BiometricsComponent.h"
#include "Components/BoxComponent.h"

ACNColdVolume::ACNColdVolume()
{
	PrimaryActorTick.bCanEverTick = false;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(500.0f, 500.0f, 250.0f));
	Area->SetCollisionProfileName(TEXT("Trigger"));
	Area->SetGenerateOverlapEvents(true);
	Area->SetCanEverAffectNavigation(false);
	Area->ShapeColor = FColor(150, 200, 255);
	SetRootComponent(Area);
}

void ACNColdVolume::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	if (UBiometricsComponent* Bio = OtherActor ? OtherActor->FindComponentByClass<UBiometricsComponent>() : nullptr)
	{
		Bio->AddColdVolume(this);
	}
}

void ACNColdVolume::NotifyActorEndOverlap(AActor* OtherActor)
{
	Super::NotifyActorEndOverlap(OtherActor);

	if (UBiometricsComponent* Bio = OtherActor ? OtherActor->FindComponentByClass<UBiometricsComponent>() : nullptr)
	{
		Bio->RemoveColdVolume(this);
	}
}
