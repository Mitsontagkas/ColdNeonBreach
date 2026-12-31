// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/DataTable.h"
#include "HackableInterface.h"
#include "Terminal.generated.h"

class UStaticMeshComponent;
class ABlastDoor;

/** Which minigame a terminal runs. Without a phone, Kaelen always sees and types the key sequence (CodeSequence). */
UENUM(BlueprintType)
enum class ECNHackPuzzleType : uint8
{
	/** Key sequence only (keys 1-4 on PC, or the 1-4 pad on the phone companion). */
	Sequence,
	/** Two steps with a phone: Whisper solves the Signal Route puzzle, then the key sequence shows up on the PC for Kaelen. */
	SignalRoute
};

// DataTable Row Structure (For 7-8/8 in the Coursework's UI Subsystem)
USTRUCT(BlueprintType)
struct FHackingProtocolRow : public FTableRowBase
{
	GENERATED_BODY()

	// Protocol name displayed on the screen
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData")
	FText ProtocolTitle = FText::FromString(TEXT("ICE-BREACH v2.4"));

	//The sequence of keys (e.g., 1, 3, 2, 4) that the player must press
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData")
	TArray<int32> CodeSequence = { 1, 3, 2, 4 };

	// How much the BPM increases per second while you hack this terminal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData")
	float StressBPMPerSecond = 15.0f;

	// punish BPM if click the wrong button
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData")
	float ErrorPenaltyBPM = 25.0f;

	//  Lore / Email that unloxks the terminal
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData", meta = (MultiLine = true))
	FText LorePayload = FText::FromString(TEXT("LOG ENTRY: Ministry firewalls compromised."));

	// --- Phone companion puzzle (UCNCompanionSubsystem) ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData|Companion")
	ECNHackPuzzleType PuzzleType = ECNHackPuzzleType::Sequence;

	/** Signal Route grid is GridSize x GridSize tiles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData|Companion", meta = (ClampMin = "3", ClampMax = "8", EditCondition = "PuzzleType == ECNHackPuzzleType::SignalRoute"))
	int32 GridSize = 5;

	/** Locked ICE tiles. Pointing a powered wire into one traces the hack (ErrorPenaltyBPM + AI noise). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData|Companion", meta = (ClampMin = "0", ClampMax = "12", EditCondition = "PuzzleType == ECNHackPuzzleType::SignalRoute"))
	int32 IceTiles = 3;

	/** Above this BPM random tiles glitch (rotate on their own). Calm down to stop it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData|Companion", meta = (ClampMin = "0", EditCondition = "PuzzleType == ECNHackPuzzleType::SignalRoute"))
	float GlitchBPMThreshold = 110.0f;

	/** Seconds between glitches while above GlitchBPMThreshold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HackingData|Companion", meta = (ClampMin = "0.25", EditCondition = "PuzzleType == ECNHackPuzzleType::SignalRoute"))
	float GlitchInterval = 2.5f;
};

UCLASS()
class COLDNEONBREACH_API ATerminal : public AActor, public IHackableInterface
{
	GENERATED_BODY()

public:
	ATerminal();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terminal|Components")
	UStaticMeshComponent* TerminalMesh;

	// Eyedropper of the level
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Terminal|Objective")
	ABlastDoor* LinkedDoor = nullptr;

	//  DataTable chooser
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terminal|DataTable")
	FDataTableRowHandle ProtocolRowHandle;

	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terminal|Fallback")
	FHackingProtocolRow FallbackProtocol;

	/** Optional DT_Logs row found when this terminal is hacked (Whisper Ops step 5b). Encrypted rows go to Whisper's phone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terminal|Logs", meta = (RowType = "/Script/ColdNeonBreach.CNLogRow"))
	FDataTableRowHandle LogOnHack;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terminal|State")
	bool bIsHacked = false;

	UFUNCTION(BlueprintPure, Category = "Terminal|Data")
	FHackingProtocolRow GetProtocolData() const;

	void CompleteTerminalHack();

	UFUNCTION(BlueprintImplementableEvent, Category = "Terminal|Events")
	void OnTerminalSuccessfullyHacked(const FText& UnlockedLore);

	virtual void Interact_Implementation(AActor* Caller) override;
	virtual FText GetInteractionPrompt_Implementation() const override;
};
