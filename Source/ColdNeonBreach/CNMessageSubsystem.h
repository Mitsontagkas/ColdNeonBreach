// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CNMessageSubsystem.generated.h"

/** How a player-facing HUD message should be styled. */
UENUM(BlueprintType)
enum class ECNMessageSeverity : uint8
{
	Info,
	Success,
	Warning,
	Alert
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCNHUDMessageSignature, FText, Message, ECNMessageSeverity, Severity, float, Duration);

/**
 * Single routing point for gameplay feedback (Tier 1 #5).
 *
 *  - PostHUDMessage: player-facing text. Broadcast to the HUD (UBiometricsHUDWidget binds to
 *    OnHUDMessage and forwards it to the "On HUD Message" Blueprint event in WBP_BiometricsHUD) and
 *    echoed to LogColdNeonBreach. Senders (doors, terminals, AI, pickups) never need to know about
 *    the player or the widget.
 *  - PostDebugMessage: developer-only on-screen text. Compiled out in Shipping and only shown
 *    while debug visuals are enabled (cheat toggle), or when bAlwaysShow is set (cheat feedback).
 *    Callers still write their own UE_LOG with the right category.
 */
UCLASS()
class COLDNEONBREACH_API UCNMessageSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Fired for every player-facing message. The HUD binds to this. */
	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Messages")
	FOnCNHUDMessageSignature OnHUDMessage;

	/** Send a player-facing message to the HUD. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Messages")
	void PostHUDMessage(FText Message, ECNMessageSeverity Severity = ECNMessageSeverity::Info, float Duration = 3.0f);

	/** Developer-only on-screen message (non-Shipping). Hidden unless debug visuals are on or bAlwaysShow. */
	void PostDebugMessage(const FString& Message, FColor Color = FColor::Cyan, float Duration = 3.0f, bool bAlwaysShow = false) const;

	/** Mirrors the debug-visuals cheat toggle, so debug screen messages follow it. Off by default. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Debug")
	void SetDebugMessagesEnabled(bool bEnabled) { bDebugMessagesEnabled = bEnabled; }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Debug")
	bool AreDebugMessagesEnabled() const { return bDebugMessagesEnabled; }

	/** Null-safe lookup from any world object (actor, component, controller). */
	static UCNMessageSubsystem* Get(const UObject* WorldContextObject);

	/** Convenience wrappers so callers don't have to null-check the subsystem. */
	static void SendHUD(const UObject* WorldContextObject, const FText& Message, ECNMessageSeverity Severity = ECNMessageSeverity::Info, float Duration = 3.0f);
	static void SendDebug(const UObject* WorldContextObject, const FString& Message, FColor Color = FColor::Cyan, float Duration = 3.0f, bool bAlwaysShow = false);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	bool bDebugMessagesEnabled = false;
};
