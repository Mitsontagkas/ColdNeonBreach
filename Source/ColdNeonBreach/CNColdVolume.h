// Cold Neon: Breach - cold area: Kaelen shivers, breathes faster and shallower, and the breath shows as vapor.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNColdVolume.generated.h"

class UBoxComponent;

/**
 * Marks a cold place (service tunnels, filtration plant). It only changes how Kaelen's body moves:
 * UBiometricsComponent::ColdAmount rises inside it. BPM, noise and stealth stay the same.
 * Scale the box to cover the area; where boxes overlap, the coldest one counts.
 */
UCLASS(Blueprintable)
class COLDNEONBREACH_API ACNColdVolume : public AActor
{
	GENERATED_BODY()

public:
	ACNColdVolume();

	/** 1 = full shivering and vapor, 0 = nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cold", meta = (ClampMin = "0", ClampMax = "1"))
	float Coldness = 1.0f;

	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;
	virtual void NotifyActorEndOverlap(AActor* OtherActor) override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cold")
	TObjectPtr<UBoxComponent> Area;
};
