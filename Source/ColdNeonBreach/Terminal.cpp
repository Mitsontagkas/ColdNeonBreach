// Fill out your copyright notice in the Description page of Project Settings.


#include "Terminal.h"
#include "BlastDoor.h"
#include "TacticalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"

ATerminal::ATerminal()
{
	PrimaryActorTick.bCanEverTick = false;

	TerminalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TerminalMesh"));
	RootComponent = TerminalMesh;
	TerminalMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

FHackingProtocolRow ATerminal::GetProtocolData() const
{
	if (!ProtocolRowHandle.IsNull())
	{
		if (const FHackingProtocolRow* FoundRow = ProtocolRowHandle.GetRow<FHackingProtocolRow>(TEXT("TerminalProtocolLookup")))
		{
			return *FoundRow;
		}
	}
	return FallbackProtocol;
}

void ATerminal::Interact_Implementation(AActor* Caller)
{
	if (bIsHacked || !Caller) return;

	if (UTacticalComponent* TacticalComp = Caller->FindComponentByClass<UTacticalComponent>())
	{
		if (TacticalComp->IsCurrentlyHacking())
		{
			TacticalComp->StopHacking();
		}
		else
		{
			TacticalComp->StartTerminalHack(this);
		}
	}
}

void ATerminal::CompleteTerminalHack()
{
	if (bIsHacked) return;
	bIsHacked = true;

	const FHackingProtocolRow Data = GetProtocolData();

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("HACK SUCCESSFUL! LORE: %s"), *Data.LorePayload.ToString()));
	}

	if (LinkedDoor)
	{
		LinkedDoor->RegisterTerminalHacked();
	}

	OnTerminalSuccessfullyHacked(Data.LorePayload);
}

FText ATerminal::GetInteractionPrompt_Implementation() const
{
	if (bIsHacked)
	{
		return FText::FromString(TEXT("TERMINAL [ALREADY BREACHED]"));
	}
	return FText::FromString(TEXT("BREACH TERMINAL [E]"));
}

