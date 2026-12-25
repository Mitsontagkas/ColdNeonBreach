// Cold Neon: Breach - Goliath Behavior Tree (vertical slice build order, S7, GDD 4.3).

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_CNGoliathGrab.generated.h"

class AStateAIController;

/**
 * The only instant kill in the game, so it always warns first: stand still for WindUpSeconds, then grab the
 * player if they are still in reach (Terminated fail state). Calls OnGrabWindUp on the enemy Blueprint when
 * the wind-up starts and OnPerformAttack when the grab lands. Runs after a Move To the TargetActor.
 */
UCLASS()
class COLDNEONBREACH_API UBTTask_CNGoliathGrab : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_CNGoliathGrab();

	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "0.0", Units = "s"))
	float WindUpSeconds = 1.5f;

	/** Horizontal reach, centre to centre. */
	UPROPERTY(EditAnywhere, Category = "Goliath", meta = (ClampMin = "50.0", Units = "cm"))
	float GrabRange = 200.0f;

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override;
	virtual FString GetStaticDescription() const override;

protected:
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

private:
	/** In reach, and either in plain sight or in a hiding spot with an audible pulse. */
	bool CanGrab(const AStateAIController& Controller) const;
};
