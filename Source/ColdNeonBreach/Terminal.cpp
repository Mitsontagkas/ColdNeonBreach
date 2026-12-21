// Fill out your copyright notice in the Description page of Project Settings.


#include "Terminal.h"
#include "BlastDoor.h"
#include "TacticalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "CNMessageSubsystem.h"
#include "CNLogSubsystem.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonHacking"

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

	UE_LOG(LogCNHacking, Log, TEXT("%s hacked (protocol '%s')"), *GetName(), *Data.ProtocolTitle.ToString());
	UCNMessageSubsystem::SendHUD(this,
		Data.LorePayload.IsEmpty()
			? LOCTEXT("HackSuccess", "HACK SUCCESSFUL")
			: FText::Format(LOCTEXT("HackSuccessLore", "HACK SUCCESSFUL // {0}"), Data.LorePayload),
		ECNMessageSeverity::Success, 6.0f);

	if (LinkedDoor)
	{
		LinkedDoor->RegisterTerminalHacked();
	}

	if (!LogOnHack.IsNull())
	{
		if (UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this))
		{
			Logs->DiscoverLog(LogOnHack);
		}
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

#undef LOCTEXT_NAMESPACE
