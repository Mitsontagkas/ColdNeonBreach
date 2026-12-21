// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/DataTable.h"
#include "HackableInterface.h"
#include "CNDataShard.generated.h"

class UStaticMeshComponent;

/**
 * A data shard Kaelen picks up (Whisper Ops step 5b, GDD 12.4b). Taking it finds its DT_Logs row:
 * an open log goes straight to the Archive Codex, an encrypted one to Whisper's phone (Redaction puzzle).
 * Interact like any IHackableInterface actor. The mesh hides and the shard stays in the level (no Destroy),
 * so a checkpoint reload does not need to respawn it; a shard whose log was already found hides on BeginPlay.
 */
UCLASS()
class COLDNEONBREACH_API ACNDataShard : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ACNDataShard();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shard|Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	/** The DT_Logs row this shard holds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shard", meta = (RowType = "/Script/ColdNeonBreach.CNLogRow"))
	FDataTableRowHandle Log;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shard")
	bool bTaken = false;

	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;

	/** After the shard is taken (play a sound / particle here). bEncrypted = it went to Whisper. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Shard")
	void OnShardTaken(bool bEncrypted);

protected:
	virtual void BeginPlay() override;

private:
	void HideShard();
};
