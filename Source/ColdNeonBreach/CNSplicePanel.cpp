// Cold Neon: Breach - splice panel of the Zone C sensory junction (C5).

#include "CNSplicePanel.h"
#include "BlastDoor.h"
#include "CNHeartbeatSensor.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/StaticMeshComponent.h"

#define LOCTEXT_NAMESPACE "ColdNeonSplicePanel"

ACNSplicePanel::ACNSplicePanel()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	SetRootComponent(MeshComp);
	MeshComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void ACNSplicePanel::Interact_Implementation(AActor* Caller)
{
	if (IsSensorBlind()) return;

	if (!Sensor || !Hatch)
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: %s not set"), *GetName(), !Sensor ? TEXT("Sensor") : TEXT("Hatch"));
	}

	if (Hatch)
	{
		Hatch->ForceUnlock();
	}
	if (Sensor)
	{
		Sensor->Blind(BlindSeconds);
	}

	// After ForceUnlock, so this replaces its generic door message.
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Spliced", "SENSOR BUS BLIND: DROP INTO THE HATCH"), ECNMessageSeverity::Success, 3.0f);
	OnSpliced();
}

FText ACNSplicePanel::GetInteractionPrompt_Implementation() const
{
	return IsSensorBlind() ? LOCTEXT("PromptBlind", "SENSORS BLIND") : LOCTEXT("PromptSplice", "SPLICE SENSOR BUS");
}

bool ACNSplicePanel::IsSensorBlind() const
{
	return Sensor && Sensor->IsBlind();
}

#undef LOCTEXT_NAMESPACE
