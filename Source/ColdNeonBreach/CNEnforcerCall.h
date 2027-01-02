// Cold Neon: Breach - alarm of the Zone A checks (A2 scanner, laser lattice): an Enforcer walks over and asks.

#pragma once

#include "CoreMinimal.h"

class AActor;
class APawn;
class AStateAIController;
class UCNSuspicionComponent;

/**
 * One alarm of a checkpoint device. Start raises the suspicion meter, holds the player in place and calls the nearest
 * Enforcer that has Questions (UCNInterrogatorComponent). From there UCNInterrogationSubsystem runs the conversation.
 *
 * The player is held because the Enforcer has to get within talking distance: whoever walks around, or stares him in
 * the face on his way, would never hear the question. They can look around and calm the pulse. The meter is frozen.
 */
class FCNEnforcerCall
{
public:
	/** Returns the pawn of the Enforcer, or null (with a warning in the log) if nobody is within Radius. */
	APawn* Start(const AActor& Caller, APawn* InPlayer, float AlarmSuspicion, float InRadius);

	/** Call it every frame of the alarm. True = the Enforcer asks right now, so the clock of the alarm must wait. */
	bool Tick(const AActor& Caller, float DeltaTime);

	/** The alarm is over: gives the controls back, if the player is still held. */
	void Stop();

	/** An Enforcer that is not asking a question is this close to Location. */
	static bool IsEnforcerNear(const AActor& Caller, const FVector& Location, double Reach);

private:
	AStateAIController* FindResponder(const AActor& Caller) const;
	void SendResponder(const AActor& Caller);

	void Hold();
	/** bHandOver: the interrogation has its own hold, so only the input lock of ours goes. */
	void Release(bool bHandOver);

	TWeakObjectPtr<APawn> Player;
	TWeakObjectPtr<UCNSuspicionComponent> Suspicion;
	TWeakObjectPtr<AStateAIController> Responder;
	float Radius = 0.0f;
	float TimeToCheck = 0.0f;
	bool bHolding = false;
};
