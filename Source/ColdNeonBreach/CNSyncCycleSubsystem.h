// Cold Neon: Breach - Sync-Cycle of the Ministry power grid (vertical slice build order, S4).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CNSyncCycleSubsystem.generated.h"

class ULightComponent;

UENUM(BlueprintType)
enum class ECNGridState : uint8
{
	Online,
	/** The transformer whines and the lights flicker: Three. Two. One. */
	Telegraph,
	/** Lights and drones are dark for a few seconds. */
	Dip,
	/** Scripted power cut (StartBlackout). The cycle waits. */
	Blackout,
	/** Scripted countdown to a blackout (StartBlackoutCountdown). Still powered, the cycle waits. */
	Interrupt
};

/** 3, 2, 1: seconds until the dip. A scripted countdown starts from its own number. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNGridCountdown, int32, SecondsLeft);
/** false = a dip or a blackout started, true = the power is back. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNGridPowerChanged, bool, bPowered);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCNHoloStutter);

/**
 * The rhythm of the district: every CN.Grid.Period seconds the grid drops for CN.Grid.DipSeconds, announced by a
 * CN.Grid.Telegraph countdown.
 *
 * Every actor with the tag "Grid" has its lights flicker in the countdown and go dark while the power is out.
 * They must be Movable or Stationary. Lights without the tag (the Compliance-C holo) stay on. Drones ask IsPowered().
 *
 * Console: CN.Grid.Dip (a dip now, countdown first), CN.Grid.Blackout <seconds>, CN.Grid.Status.
 */
UCLASS()
class COLDNEONBREACH_API UCNSyncCycleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCNSyncCycleSubsystem* Get(const UObject* WorldContextObject);

	// --- Events ---

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Grid")
	FOnCNGridCountdown OnGridCountdown;

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Grid")
	FOnCNGridPowerChanged OnGridPowerChanged;

	/** Every CN.Grid.HoloStutter seconds, also during a dip. Silent in a blackout. */
	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Grid")
	FOnCNHoloStutter OnHoloStutter;

	// --- API ---

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Grid")
	ECNGridState GetGridState() const { return State; }

	/** false during a dip or a blackout. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Grid")
	bool IsPowered() const { return State != ECNGridState::Dip && State != ECNGridState::Blackout; }

	/** Brightness of the grid lights, 0 to 1. For emissive materials in Blueprint. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Grid")
	float GetLightScale() const { return LightScale; }

	/** Seconds until the next dip or scripted blackout starts. 0 while the power is out, -1 when the automatic cycle is off. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Grid")
	float GetSecondsToDip() const;

	/** Seconds until the power is back. 0 while it is on, and in a blackout without a time limit. */
	float GetOutageSecondsLeft() const { return OutageTimeLeft; }

	/** Starts the countdown to a dip now. Ignored if one is already running or the power is out. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Grid")
	void TriggerDip();

	/** Cuts the power without a countdown. Seconds 0 = until EndBlackout. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Grid")
	void StartBlackout(float Seconds = 60.0f);

	/**
	 * Scripted: Countdown seconds with power, then a blackout of BlackoutSeconds. In the last LightsOutSeconds the grid
	 * lights within Radius of Location go out one by one, the farthest first. The others go out with the power. A running
	 * dip ends at once.
	 * false = a blackout or another countdown is already running.
	 */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Grid")
	bool StartBlackoutCountdown(float Countdown, float BlackoutSeconds, float LightsOutSeconds, FVector Location, float Radius);

	/** The power comes back in Seconds at the latest. Only shortens a running blackout, never a dip. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Grid")
	void ShortenBlackout(float Seconds = 3.0f);

	/** Ends a blackout, or cancels the countdown to one. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Grid")
	void EndBlackout();

	void DebugStatus() const;

	// --- UTickableWorldSubsystem ---
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FGridLight
	{
		TWeakObjectPtr<ULightComponent> Light;
		float Intensity = 0.0f;
	};

	void StartTelegraph(float Seconds);
	void UpdateTelegraph(float DeltaTime);
	void UpdateInterrupt(float DeltaTime);
	void CutPower(ECNGridState NewState, float Seconds);
	void RestorePower();
	void UpdateHolo(float DeltaTime);

	/** Finds the tagged lights again before each dip, so streamed levels need no registration. */
	void GatherLights();
	void SetLightScale(float NewScale);
	void ApplyLightScale();

	ECNGridState State = ECNGridState::Online;
	float TimeToDip = 0.0f;
	int32 LastCountdown = 0;
	/** Seconds left without power. 0 = no time limit (blackout only). */
	float OutageTimeLeft = 0.0f;
	float TimeToStutter = 0.0f;

	/** Interrupt only: the blackout that follows, and how long the lights take to go out. */
	float NextBlackoutSeconds = 0.0f;
	float InterruptLightsOutSeconds = 0.0f;
	/** Interrupt only: GridLights is sorted, the ones from FirstNearLight on go out one by one. NextLightOut is the next. */
	int32 FirstNearLight = 0;
	int32 NextLightOut = 0;

	TArray<FGridLight> GridLights;
	float LightScale = 1.0f;
};
