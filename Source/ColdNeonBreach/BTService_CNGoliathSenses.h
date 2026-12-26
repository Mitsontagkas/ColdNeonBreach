// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTService.h"
#include "BTService_CNGoliathSenses.generated.h"

/**
 * Goes on the root Selector of BT_Goliath. Decides whether the Goliath has the player: seen (not hiding), or
 * the pulse heard within HeardCloseRange, which also works on a hiding spot. Writes TargetActor through the
 * controller and sets the walking speed for the current state. Noises arrive separately, as SearchLocation.
 */
UCLASS()
class COLDNEONBREACH_API UBTService_CNGoliathSenses : public UBTService
{
	GENERATED_BODY()

public:
	UBTService_CNGoliathSenses();

	/** An audible pulse this close gives the player away without seeing them. */
	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "0.0", Units = "cm"))
	float HeardCloseRange = 200.0f;

	/** Keeps chasing this long after it last saw or heard the player, so a pillar or a turn does not end the
	 *  chase. Hiding or passing out ends it at once. */
	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "0.0", Units = "s"))
	float LoseTargetSeconds = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Goliath|Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float PatrolSpeed = 200.0f;

	UPROPERTY(EditAnywhere, Category = "Goliath|Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SearchSpeed = 280.0f;

	/** Below the player's sprint, so running gets away (and raises the BPM). */
	UPROPERTY(EditAnywhere, Category = "Goliath|Speed", meta = (ClampMin = "0.0", Units = "cm/s"))
	float ChaseSpeed = 400.0f;

	virtual FString GetStaticDescription() const override;

protected:
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};
