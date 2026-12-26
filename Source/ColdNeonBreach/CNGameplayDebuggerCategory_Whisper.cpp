// Fill out your copyright notice in the Description page of Project Settings.

#include "CNGameplayDebuggerCategory_Whisper.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "CNCompanionSubsystem.h"
#include "CNLogSubsystem.h"
#include "CNSecurityCamera.h"
#include "CNWhisperOpsComponent.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace CNWhisperDebugUtil
{
	static const TCHAR* LinkText(ECNWhisperLinkState State)
	{
		switch (State)
		{
		case ECNWhisperLinkState::Online:      return TEXT("{green}ONLINE");
		case ECNWhisperLinkState::ReverseHack: return TEXT("{red}REVERSE HACK");
		case ECNWhisperLinkState::Blackout:    return TEXT("{red}BLACKOUT");
		default:                               return TEXT("{grey}OFFLINE");
		}
	}

	static FColor CameraColor(ECNCameraState State)
	{
		switch (State)
		{
		case ECNCameraState::Suspicious: return FColor::Yellow;
		case ECNCameraState::Alert:      return FColor::Red;
		case ECNCameraState::Looped:     return FColor::Cyan;
		case ECNCameraState::Disabled:   return FColor::Silver;
		default:                         return FColor::Green;
		}
	}
}

FCNGameplayDebuggerCategory_Whisper::FCNGameplayDebuggerCategory_Whisper()
{
	// Shows the player's Whisper state, so it needs no selected actor.
	bShowOnlyWithDebugActor = false;
}

TSharedRef<FGameplayDebuggerCategory> FCNGameplayDebuggerCategory_Whisper::MakeInstance()
{
	return MakeShareable(new FCNGameplayDebuggerCategory_Whisper());
}

void FCNGameplayDebuggerCategory_Whisper::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	UWorld* World = OwnerPC ? OwnerPC->GetWorld() : nullptr;
	APawn* Pawn = OwnerPC ? OwnerPC->GetPawn() : nullptr;
	UCNWhisperOpsComponent* Ops = Pawn ? Pawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
	if (!World || !Ops)
	{
		AddTextLine(TEXT("{red}No CNWhisperOps component on the player pawn"));
		return;
	}

	const double Now = World->GetTimeSeconds();
	const double RealNow = FPlatformTime::Seconds();
	UGameInstance* GameInstance = World->GetGameInstance();
	UCNCompanionSubsystem* Companion = GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr;

	// --- Link, Trace, phone ---
	FString Phone = TEXT("{grey}none");
	if (Companion && Companion->IsPhoneConnected())
	{
		Phone = FString::Printf(TEXT("{green}linked{white} (last request %.1f s ago)"), RealNow - Companion->LastPhoneRequestTime);
	}
	AddTextLine(FString::Printf(TEXT("{white}Link: %s{white}   Trace: {yellow}%.1f{white}   Phone: %s"),
		CNWhisperDebugUtil::LinkText(Ops->LinkState), Ops->Trace, *Phone));

	// --- Solo mode ---
	FString Solo;
	if (!UCNWhisperOpsComponent::IsAIWhisperEnabled())
	{
		Solo = TEXT("{grey}off (CN.Whisper.AI 1 to switch on)");
	}
	else if (Ops->IsAIWhisperActive())
	{
		Solo = FString::Printf(TEXT("{green}ACTING{white} (think %.1f s, loop at %d%%, ping within %.0f m, cooldown x%.1f)"),
			Ops->AIThinkInterval, FMath::RoundToInt(Ops->AILoopDetection * 100.0f), Ops->AIPingRange / 100.0f, Ops->AICooldownMultiplier);
	}
	else
	{
		Solo = TEXT("{yellow}on, standing by (phone linked or link busy)");
	}
	AddTextLine(FString::Printf(TEXT("{white}AI Whisper: %s"), *Solo));

	// --- Cooldowns ---
	FString Cooldowns;
	for (const FName& Name : Ops->GetPhoneAbilities())
	{
		const float Left = Ops->GetCooldownLeft(Name);
		Cooldowns += Left > 0.0f
			? FString::Printf(TEXT("{white}%s {yellow}%.1fs   "), *Name.ToString(), Left)
			: FString::Printf(TEXT("{white}%s {green}ready   "), *Name.ToString());
	}
	AddTextLine(Cooldowns);

	// --- Last AI action ---
	const AActor* AITarget = Ops->AILastTarget.Get();
	if (!Ops->AILastAbility.IsNone())
	{
		AddTextLine(FString::Printf(TEXT("{white}Last AI action: {yellow}%s{white} on %s, %.1f s ago"),
			*Ops->AILastAbility.ToString(), *GetNameSafe(AITarget), Now - Ops->AILastTime));
	}

	// --- Feed and logs ---
	FString Feed = TEXT("{grey}closed");
	if (Companion && Companion->CamJpegId != INDEX_NONE && RealNow - Companion->CamJpegTime < 1.0)
	{
		Feed = FString::Printf(TEXT("{yellow}camera %d"), Companion->CamJpegId);
	}
	int32 Locked = 0;
	float NextAuto = -1.0f;
	if (const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(World))
	{
		for (const FCNLogEntry& Entry : Logs->GetLogs())
		{
			if (Entry.State != ECNLogState::Locked) continue;
			++Locked;
			NextAuto = NextAuto < 0.0f ? Entry.AutoDecryptLeft : FMath::Min(NextAuto, Entry.AutoDecryptLeft);
		}
	}
	AddTextLine(FString::Printf(TEXT("{white}Pinged: {yellow}%d{white}   Feed: %s{white}   Encrypted logs: {yellow}%d%s"),
		Ops->PingedUntil.Num(), *Feed, Locked,
		Locked > 0 ? *FString::Printf(TEXT("{white} (next auto-decrypt %.0f s)"), NextAuto) : TEXT("")));

	// --- World: cameras ---
	for (TActorIterator<ACNSecurityCamera> It(World); It; ++It)
	{
		const ACNSecurityCamera* Camera = *It;
		const USceneComponent* Head = Camera->Pivot ? Camera->Pivot.Get() : Camera->GetRootComponent();
		if (!Head) continue;

		const FVector Origin = Head->GetComponentLocation();
		const float Yaw = Camera->GetViewYaw();
		const FColor Color = CNWhisperDebugUtil::CameraColor(Camera->GetCameraState());

		TArray<FVector> Cone;
		Cone.Add(Origin);
		constexpr int32 ArcSteps = 8;
		for (int32 Step = 0; Step <= ArcSteps; ++Step)
		{
			const float A = Yaw - Camera->ViewHalfAngle + 2.0f * Camera->ViewHalfAngle * Step / ArcSteps;
			Cone.Add(Origin + FRotator(0.0f, A, 0.0f).Vector() * Camera->ViewDistance);
		}
		Cone.Add(Origin);
		AddShape(FGameplayDebuggerShape::MakePolyline(Cone, 2.0f, Color, FString()));

		const FString Name = Camera->CameraName.IsEmpty() ? Camera->GetName() : Camera->CameraName;
		AddShape(FGameplayDebuggerShape::MakePoint(Origin, 12.0f, Color,
			FString::Printf(TEXT("%s %s %d%%%s"), *Name, ACNSecurityCamera::StateCode(Camera->GetCameraState()),
				FMath::RoundToInt(Camera->GetDetection() * 100.0f), Camera->bAllowAILoop ? TEXT("") : TEXT(" (no AI loop)"))));
	}

	// --- World: pinged enemies, AI target ---
	for (const TPair<TWeakObjectPtr<AActor>, double>& Pair : Ops->PingedUntil)
	{
		if (const AActor* Enemy = Pair.Key.Get())
		{
			AddShape(FGameplayDebuggerShape::MakePoint(Enemy->GetActorLocation() + FVector(0.0f, 0.0f, 120.0f), 25.0f, FColor::Orange,
				FString::Printf(TEXT("PING %.1f s"), Pair.Value - Now)));
		}
	}
	if (AITarget && Now - Ops->AILastTime < 3.0)
	{
		AddShape(FGameplayDebuggerShape::MakeSegment(Pawn->GetActorLocation(), AITarget->GetActorLocation(), 4.0f, FColor::Magenta,
			FString::Printf(TEXT("AI %s"), *Ops->AILastAbility.ToString())));
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER
