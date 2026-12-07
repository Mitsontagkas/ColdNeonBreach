// Fill out your copyright notice in the Description page of Project Settings.

#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

bool UCNMessageSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Only real gameplay worlds (PIE + packaged game), not editor previews.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UCNMessageSubsystem::PostHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration)
{
	UE_LOG(LogColdNeonBreach, Verbose, TEXT("[HUD:%s] %s"), *UEnum::GetValueAsString(Severity), *Message.ToString());
	OnHUDMessage.Broadcast(Message, Severity, FMath::Max(0.5f, Duration));
}

void UCNMessageSubsystem::PostDebugMessage(const FString& Message, FColor Color, float Duration, bool bAlwaysShow) const
{
#if !UE_BUILD_SHIPPING
	if ((bDebugMessagesEnabled || bAlwaysShow) && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, Duration, Color, Message);
	}
#endif
}

UCNMessageSubsystem* UCNMessageSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		return World->GetSubsystem<UCNMessageSubsystem>();
	}
	return nullptr;
}

void UCNMessageSubsystem::SendHUD(const UObject* WorldContextObject, const FText& Message, ECNMessageSeverity Severity, float Duration)
{
	if (UCNMessageSubsystem* Subsystem = Get(WorldContextObject))
	{
		Subsystem->PostHUDMessage(Message, Severity, Duration);
	}
}

void UCNMessageSubsystem::SendDebug(const UObject* WorldContextObject, const FString& Message, FColor Color, float Duration, bool bAlwaysShow)
{
#if !UE_BUILD_SHIPPING
	if (const UCNMessageSubsystem* Subsystem = Get(WorldContextObject))
	{
		Subsystem->PostDebugMessage(Message, Color, Duration, bAlwaysShow);
	}
#endif
}
