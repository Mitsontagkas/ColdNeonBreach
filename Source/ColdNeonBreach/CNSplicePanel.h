// Cold Neon: Breach - splice panel of the Zone C sensory junction (C5).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "CNSplicePanel.generated.h"

class ABlastDoor;
class ACNHeartbeatSensor;
class UStaticMeshComponent;

/**
 * The manual override of the sensor bus. Interact blinds the heartbeat sensor for BlindSeconds and opens the floor
 * hatch to the crawlspace. It can be used again once the sensors are back; the hatch stays open.
 */
UCLASS()
class COLDNEONBREACH_API ACNSplicePanel : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ACNSplicePanel();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Splice|Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Splice")
	TObjectPtr<ACNHeartbeatSensor> Sensor;

	/** The floor hatch: a BlastDoor whose panel slides sideways. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Splice")
	TObjectPtr<ABlastDoor> Hatch;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splice", meta = (ClampMin = "0.5", Units = "s"))
	float BlindSeconds = 6.0f;

	/** Sparks, sound. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Splice")
	void OnSpliced();

	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

private:
	bool IsSensorBlind() const;
};
