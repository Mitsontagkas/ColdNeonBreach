// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/DataTable.h"
#include "HackableInterface.h"
#include "Terminal.generated.h"

class UStaticMeshComponent;
class ABlastDoor;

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
