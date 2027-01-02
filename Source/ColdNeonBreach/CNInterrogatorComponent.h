// Cold Neon: Breach - Enforcer interrogation (vertical slice build order, S3).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "CNInterrogatorComponent.generated.h"

class AStateAIController;
class USoundBase;

/** One question of DT_Interrogation. Three separate answers, so the CSV stays readable. */
USTRUCT(BlueprintType)
struct COLDNEONBREACH_API FCNInterrogationRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	FText Question;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	FText Answer1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	FText Answer2;

	/** Leave it empty for a question with two answers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	FText Answer3;

	/** Number of the right answer: 1, 2 or 3. The player sees the answers in a random order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation", meta = (ClampMin = "1", ClampMax = "3"))
	int32 CorrectAnswer = 1;

	/** The player's voice for Answer1. The Enforcer reacts once it ends. Leave it empty for a silent answer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	TObjectPtr<USoundBase> Voice1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	TObjectPtr<USoundBase> Voice2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrogation")
	TObjectPtr<USoundBase> Voice3;

	/**
	 * The answers in a random order, so the key is not worth remembering after a retry. Always three entries, empty
	 * ones have no answer. OutCorrect is the number of the right one, 0 = the row points to an empty answer.
	 */
	void GetShuffledAnswers(TArray<FText>& OutTexts, TArray<TObjectPtr<USoundBase>>& OutVoices, int32& OutCorrect) const;
};

/**
 * Goes on an Enforcer that questions the player. While the Enforcer is suspicious (S1, meter at 50%) it walks up to
 * the player, and UCNInterrogationSubsystem runs the conversation once it gets there. Enforcers without this
 * component, or without questions, only stare.
 */
UCLASS(ClassGroup = (ColdNeon), meta = (BlueprintSpawnableComponent, DisplayName = "CN Interrogator"))
class COLDNEONBREACH_API UCNInterrogatorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCNInterrogatorComponent();

	/** Rows of DT_Interrogation, asked in this order. The first three count. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation", meta = (RowType = "/Script/ColdNeonBreach.CNInterrogationRow"))
	TArray<FDataTableRowHandle> Questions;

	/** At this BPM or above even the right answer sounds like a lie. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation", meta = (ClampMin = "60"))
	float MaxBPM = 100.0f;

	/** Time for each answer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation", meta = (ClampMin = "1", Units = "s"))
	float AnswerSeconds = 6.0f;

	/** After a pass no Enforcer asks again for this long. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation", meta = (ClampMin = "0", Units = "s"))
	float CooldownSeconds = 30.0f;

	/** How far from the player the Enforcer stops. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation", meta = (ClampMin = "100", Units = "cm"))
	float StopDistance = 200.0f;

	/** Tutorial line on the HUD. Turn it on for the first Enforcer of the level; it goes away after the first pass. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation")
	bool bShowCodexHint = false;

	/** Off = the normal camera stays. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation|Camera")
	bool bCloseUp = true;

	/** Distance from the camera to the face. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation|Camera", meta = (ClampMin = "40", Units = "cm"))
	float CloseUpDistance = 110.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation|Camera", meta = (ClampMin = "20", ClampMax = "100"))
	float CloseUpFOV = 50.0f;

	/** Bone or socket the camera looks at. Without it the pawn's eye height is used. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interrogation|Camera")
	FName FaceBone = TEXT("head");

	/** The rows that exist, at most three. */
	void GetQuestionRows(TArray<FCNInterrogationRow>& OutRows) const;

	FVector GetFaceLocation() const;

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** The controller of our pawn, if it is staring at a suspect right now. */
	AStateAIController* GetAttentiveController() const;

	void StopApproach();

	/** Set while we walk up to the player. */
	TWeakObjectPtr<AStateAIController> ApproachController;
	float TimeToNextMove = 0.0f;
	float TimeToWaitLog = 0.0f;
};
