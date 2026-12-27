// Cold Neon: Breach - fingerprints on the Data-Hub terminal (vertical slice build order, S10).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "CNPrintWipe.generated.h"

class ATerminal;
class UCNWhisperOpsComponent;
class UStaticMeshComponent;

UENUM()
enum class ECNPrintState : uint8
{
	/** The terminal is not hacked yet. */
	Clean,
	Dirty,
	Wiping,
	Wiped
};

/**
 * Stands next to a terminal. Hacking the terminal leaves Kaelen's prints on it. Interact wipes them, if the player
 * stays close for WipeSeconds. Prints that are still there when the next checkpoint activates (C-CP1, after the vent)
 * raise Whisper's Trace, and it does not decay below that amount until Kaelen cuts it at a junction box or relay.
 */
UCLASS()
class COLDNEONBREACH_API ACNPrintWipe : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ACNPrintWipe();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Prints|Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	/** The terminal that gets the prints. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Prints")
	TObjectPtr<ATerminal> Terminal;

	/** Trace for leaving without a wipe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Prints", meta = (ClampMin = "0", ClampMax = "99"))
	float PrintTrace = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Prints", meta = (ClampMin = "0.1", Units = "s"))
	float WipeSeconds = 2.0f;

	/** Walking further away than this stops the wipe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Prints", meta = (ClampMin = "100", Units = "cm"))
	float MaxDistance = 250.0f;

	/** Cloth on metal: sound, animation. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Prints")
	void OnWipeStarted();

	/** bWiped false = the player walked away. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Prints")
	void OnWipeEnded(bool bWiped);

	virtual void Tick(float DeltaTime) override;
	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

protected:
	virtual void BeginPlay() override;

private:
	bool CanKeepWiping() const;

	ECNPrintState PrintState = ECNPrintState::Clean;
	float WipeLeft = 0.0f;
	TWeakObjectPtr<AActor> Wiper;
	/** The player's component that carries the prints to the next checkpoint. */
	TWeakObjectPtr<UCNWhisperOpsComponent> PrintOwner;
};
