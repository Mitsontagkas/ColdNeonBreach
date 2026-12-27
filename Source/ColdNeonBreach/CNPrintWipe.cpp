// Cold Neon: Breach - fingerprints on the Data-Hub terminal (vertical slice build order, S10).

#include "CNPrintWipe.h"
#include "BiometricsComponent.h"
#include "CNMessageSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "ColdNeonBreach.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Terminal.h"

#define LOCTEXT_NAMESPACE "ColdNeonPrints"

ACNPrintWipe::ACNPrintWipe()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	SetRootComponent(MeshComp);
	MeshComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void ACNPrintWipe::BeginPlay()
{
	Super::BeginPlay();

	if (!Terminal)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: Terminal not set, no prints"), *GetName());
	}
}

void ACNPrintWipe::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (PrintState == ECNPrintState::Clean && Terminal && Terminal->bIsHacked)
	{
		const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
		UCNWhisperOpsComponent* Ops = Player ? Player->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
		if (!Ops) return;

		PrintState = ECNPrintState::Dirty;
		PrintOwner = Ops;
		Ops->SetPendingPrints(PrintTrace);
		UE_LOG(LogCNGame, Log, TEXT("Prints: left on %s, Trace +%.0f at the next checkpoint"), *Terminal->GetName(), PrintTrace);
	}
	else if (PrintState == ECNPrintState::Wiping)
	{
		if (!CanKeepWiping())
		{
			PrintState = ECNPrintState::Dirty;
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("WipeStopped", "PRINTS NOT WIPED"), ECNMessageSeverity::Warning, 2.0f);
			OnWipeEnded(false);
			return;
		}

		WipeLeft -= DeltaTime;
		if (WipeLeft <= 0.0f)
		{
			PrintState = ECNPrintState::Wiped;
			if (UCNWhisperOpsComponent* Ops = PrintOwner.Get())
			{
				Ops->SetPendingPrints(0.0f);
			}
			UE_LOG(LogCNGame, Log, TEXT("Prints: wiped"));
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Wiped", "PRINTS WIPED"), ECNMessageSeverity::Success, 2.5f);
			OnWipeEnded(true);
		}
	}
}

bool ACNPrintWipe::CanKeepWiping() const
{
	const AActor* Player = Wiper.Get();
	if (!Player || FVector::Dist(Player->GetActorLocation(), GetActorLocation()) > MaxDistance) return false;

	const UBiometricsComponent* Bio = Player->FindComponentByClass<UBiometricsComponent>();
	return !Bio || !Bio->bHasPassedOut;
}

void ACNPrintWipe::Interact_Implementation(AActor* Caller)
{
	if (PrintState != ECNPrintState::Dirty || !Caller) return;

	PrintState = ECNPrintState::Wiping;
	Wiper = Caller;
	WipeLeft = WipeSeconds;
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Wiping", "WIPING PRINTS: STAY CLOSE"), ECNMessageSeverity::Info, WipeSeconds);
	OnWipeStarted();
}

FText ACNPrintWipe::GetInteractionPrompt_Implementation() const
{
	switch (PrintState)
	{
	case ECNPrintState::Dirty:  return LOCTEXT("PromptDirty", "WIPE PRINTS");
	case ECNPrintState::Wiping: return LOCTEXT("PromptWiping", "WIPING...");
	case ECNPrintState::Wiped:  return LOCTEXT("PromptWiped", "PRINTS WIPED");
	default:                  return LOCTEXT("PromptClean", "NO PRINTS YET");
	}
}

#undef LOCTEXT_NAMESPACE
