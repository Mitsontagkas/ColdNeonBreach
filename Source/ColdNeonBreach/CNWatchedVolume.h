// Cold Neon: Breach - Watched (public, social stealth) area (vertical slice build order, S1).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNWatchedVolume.generated.h"

class UBoxComponent;
class UArrowComponent;

/**
 * Marks a public space where Kaelen may be seen (GDD 3.1 Watched): A3 concourse, B1 gate, B4 forecourt.
 * Inside it, Enforcers do not engage on sight; they fill UCNSuspicionComponent instead. Everywhere else
 * is restricted or Alone, where being seen by an Enforcer is an instant Alert.
 *
 * Optional crowd flow: tick bHasCrowdFlow and rotate the FlowArrow (yaw) the way the crowd walks.
 * Walking against it raises suspicion (cadence). Scale the box to cover the area; overlapping boxes are fine.
 */
UCLASS(Blueprintable)
class COLDNEONBREACH_API ACNWatchedVolume : public AActor
{
	GENERATED_BODY()

public:
	ACNWatchedVolume();

	/** For logs and debug, e.g. "A3 Concourse". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Watched")
	FName ZoneName = NAME_None;

	/** Walking against the FlowArrow raises suspicion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Watched")
	bool bHasCrowdFlow = false;

	/** Horizontal direction of the crowd (FlowArrow forward, Z removed). */
	UFUNCTION(BlueprintPure, Category = "Watched")
	FVector GetFlowDirection() const;

	UBoxComponent* GetArea() const { return Area; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Watched")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Watched")
	TObjectPtr<UArrowComponent> FlowArrow;
};
