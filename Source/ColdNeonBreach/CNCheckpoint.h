// Cold Neon: Breach - checkpoint volume (vertical slice build order, S0).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNCheckpoint.generated.h"

class UBoxComponent;
class UCapsuleComponent;
class UArrowComponent;
class UPrimitiveComponent;

/**
 * Walk into the box and this becomes the respawn point (UCNCheckpointSubsystem).
 *
 * The capsule marks where and which way the player respawns: move it to a clear spot on the floor, like a
 * PlayerStart. Checkpoints only move forward: one with a lower or equal Order than the current one is ignored,
 * which matches the one-way transitions of Sector 4 (A-CP0..2, B-CP0..1, C-CP..).
 */
UCLASS(Blueprintable)
class COLDNEONBREACH_API ACNCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	ACNCheckpoint();

	/** Unique id, e.g. "A-CP1". Used by the save state, the fail counters and CN.Checkpoint.Goto. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	FName CheckpointId = NAME_None;

	/** Higher = further along the descent. A checkpoint never replaces one with a higher or equal Order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	int32 Order = 0;

	/** Streamed sublevels that must be visible before the player respawns here (the zone this checkpoint sits in). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	TArray<TSoftObjectPtr<UWorld>> LevelsToLoad;

	/** Shows "CHECKPOINT" on the HUD when it activates. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	bool bShowHUDMessage = true;

	UFUNCTION(BlueprintPure, Category = "Checkpoint")
	FTransform GetSpawnTransform() const;

	/** Long package names of LevelsToLoad (e.g. /Game/Maps/Sector4_ZoneC). */
	TArray<FString> GetLevelPackageNames() const;

	UBoxComponent* GetTrigger() const { return Trigger; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	TObjectPtr<UBoxComponent> Trigger;

	/** Respawn spot (editor only, no collision). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	TObjectPtr<UCapsuleComponent> SpawnCapsule;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Checkpoint")
	TObjectPtr<UArrowComponent> SpawnArrow;

private:
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
};
