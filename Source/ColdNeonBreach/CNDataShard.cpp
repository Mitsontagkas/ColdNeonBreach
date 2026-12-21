// Fill out your copyright notice in the Description page of Project Settings.

#include "CNDataShard.h"
#include "CNLogSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "ColdNeonBreach.h"

#define LOCTEXT_NAMESPACE "ColdNeonLogs"

ACNDataShard::ACNDataShard()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	RootComponent = MeshComp;
	MeshComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void ACNDataShard::BeginPlay()
{
	Super::BeginPlay();

	// Already found this run (checkpoint reload, level streamed back in).
	const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (Logs && !Log.IsNull() && Logs->HasLog(Log))
	{
		HideShard();
	}
}

void ACNDataShard::Interact_Implementation(AActor* Caller)
{
	if (bTaken || !Caller) return;

	UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	const FCNLogRow* Row = Log.GetRow<FCNLogRow>(TEXT("CNDataShard"));
	if (!Logs || !Row)
	{
		UE_LOG(LogCNLogs, Warning, TEXT("%s: no log row set (Log = %s)"), *GetName(), *Log.RowName.ToString());
		return;
	}

	const bool bEncrypted = Row->bEncrypted;
	Logs->DiscoverLog(Log); // HUD message, phone event and Codex are handled there
	HideShard();
	OnShardTaken(bEncrypted);
}

FText ACNDataShard::GetInteractionPrompt_Implementation() const
{
	return bTaken ? FText::GetEmpty() : LOCTEXT("ShardPrompt", "TAKE DATA SHARD");
}

void ACNDataShard::HideShard()
{
	bTaken = true;
	if (MeshComp)
	{
		MeshComp->SetVisibility(false, true);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

#undef LOCTEXT_NAMESPACE
