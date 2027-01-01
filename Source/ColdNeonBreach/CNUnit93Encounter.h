// Cold Neon: Breach - scripted Unit-93 encounter at the end of the Zone A service tunnel (A5).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HackableInterface.h"
#include "CNUnit93Encounter.generated.h"

class UBoxComponent;
class UPointLightComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/**
 * Unit-93 stands in front of the crawlspace, the only way out of the tunnel. When the player comes near in the
 * blackout, the power comes back early (Three. Two. One.) and it wakes: EraseSeconds until it charges. Only its touch
 * is Terminated, and it is faster than the player.
 *
 * Interact on the magnetic dampener of the last power conduit staggers it for StaggerSeconds, once, also in the middle
 * of the charge. The crawlspace is free then, for good: whoever is still in the tunnel (or comes back to it)
 * RebootSeconds after that is charged again.
 *
 * No AI on purpose: the encounter runs the same way after every Retry. The hunting Unit-93 is BP_HeavyGoliath (Zone C).
 *
 * Place the actor on the floor in front of the crawlspace, with its arrow (X) towards the player. The defaults of all
 * components fit the greybox at world -13766, -5960, 300, yaw 180.
 */
UCLASS()
class COLDNEONBREACH_API ACNUnit93Encounter : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ACNUnit93Encounter();

	virtual void Tick(float DeltaTime) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<USceneComponent> Root;

	/** Steps aside in the stagger and charges, with the body and the optic on it. The actor itself stays. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<USceneComponent> BodyPivot;

	/** The look only, no collision. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<USkeletalMeshComponent> Body;

	/** The red eye. Dark until it wakes, and while it is staggered. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UPointLightComponent> Optic;

	/** Invisible, closes the crawlspace for the player until the stagger. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UBoxComponent> Blocker;

	/** The end of the tunnel. The player in here brings the power back. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UBoxComponent> WakeTrigger;

	/** Inside the crawlspace: the player is safe. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UBoxComponent> EscapeTrigger;

	/** On the last power conduit. The only part that answers to Interact. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UStaticMeshComponent> Dampener;

	/** On while the dampener can be used. Pulses after the first Terminated. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Unit-93|Components")
	TObjectPtr<UPointLightComponent> DampenerLight;

	// --- Timing ---

	/** The blackout is cut down to this many seconds when the player comes near. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "0.5", Units = "s"))
	float PowerReturnSeconds = 3.0f;

	/** From waking up to the charge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "2", Units = "s"))
	float EraseSeconds = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "1", Units = "s"))
	float StaggerSeconds = 5.0f;

	/** From the end of the stagger to the next charge, for a player who is still (or again) in the tunnel. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "1", Units = "s"))
	float RebootSeconds = 3.0f;

	// --- Charge ---

	/** At the start of the charge. The player sprints at about 700. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "100", ForceUnits = "cm/s"))
	float ChargeSpeed = 800.0f;

	/** Speed it gains every second, so that running away never works for long. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "0"))
	float ChargeAcceleration = 250.0f;

	/** Distance to the player at which the charge ends with the grab. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "50", Units = "cm"))
	float GrabReach = 150.0f;

	// --- Stagger ---

	/** Where the stagger sends the body, relative to the actor, if it still stands in front of the crawlspace. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93")
	FVector StaggerOffset = FVector(0.0f, 190.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Unit-93", meta = (ClampMin = "10"))
	float StaggerMoveSpeed = 450.0f;

	// --- Events for the Blueprint child (voice, sound, animation) ---

	/** The lights are back and it sees the player: "Thought-crime detected. Directive: Erasure." */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnWake();

	/** Every second until the charge, from EraseSeconds (or RebootSeconds) down to 1. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnEraseTick(int32 SecondsLeft);

	/** It starts to run at the player: run animation. Ends with OnErase, OnStaggered or OnPlayerEscaped. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnCharge();

	/** The dampener fired: sparks, stagger animation. Stops the charge too. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnStaggered();

	/** The stagger is over, it stands up. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnReboot();

	/** The charge reached the player: the slam. Together with the Terminated screen, except in god mode. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnErase();

	/** The player is in the crawlspace. Again after every time that the player comes back to the tunnel. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Unit-93")
	void OnPlayerEscaped();

	// --- IHackableInterface ---

	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

protected:
	virtual void BeginPlay() override;

private:
	enum class EState : uint8
	{
		Waiting,
		/** The player is near, the power is on its way back. */
		PowerReturning,
		Erasing,
		Charging,
		Staggered,
		Rebooting,
		/** The player is in the crawlspace or behind it. Coming back to the tunnel goes on with the encounter. */
		Escaped,
		/** The charge reached the player. */
		Done
	};

	bool IsPlayerIn(const UBoxComponent& Box) const;
	void CallPowerBack();
	void Wake();
	/** Counts TimeLeft down, true at zero. HUDSeconds: the last seconds that the HUD shows. */
	bool UpdateCountdown(float DeltaTime, int32 HUDSeconds);
	/** The dampener was used (or god mode): the player can pass. */
	bool IsCrawlspaceFree() const;
	void UpdateStagger(float DeltaTime);
	void UpdateEscaped();
	void StartReboot();
	void StartCharge();
	void UpdateCharge(float DeltaTime);
	/** Along the NavMesh, or straight at the player where there is none. */
	void UpdateChargePath(const FVector& PlayerFeet);
	void Erase();
	void Escape();
	void UpdateDampenerLight() const;

	EState State = EState::Waiting;
	float TimeLeft = 0.0f;
	/** The stagger is not over yet. */
	bool bIsDown = false;
	float DownTimeLeft = 0.0f;
	bool bStepsAside = false;
	/** Last whole second that was announced. */
	int32 LastSecond = 0;
	/** The player was already Terminated at this checkpoint: show the way out. */
	bool bShowHint = false;

	float CurrentChargeSpeed = 0.0f;
	float PathAge = 0.0f;
	/** Next points of the charge, the player last. */
	TArray<FVector> ChargePath;

	float OpticIntensity = 0.0f;
	float DampenerIntensity = 0.0f;
};
