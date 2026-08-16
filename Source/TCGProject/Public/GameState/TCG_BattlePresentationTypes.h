#pragma once

#include "CoreMinimal.h"
#include "TCG_BattlePresentationTypes.generated.h"

UENUM(BlueprintType)
enum class ETCGBattleSelectionStage : uint8
{
	None UMETA(DisplayName = "None"),
	ChooseAttacker UMETA(DisplayName = "Choose Attacker"),
	ChooseTarget UMETA(DisplayName = "Choose Target")
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGBattlePresentationEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	int32 FieldIndex = INDEX_NONE;

	/** Explicit authority-authored attacker identity. Field-index parity is not a rule. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	int32 AttackerPlayerIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	FGuid AttackerCardInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	FGuid DefenderCardInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	FName AttackerZoneId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	FName DefenderZoneId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	bool bAttackerEffectCue = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle")
	bool bDefenderResponseCue = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Battle", meta = (ClampMin = "0.0"))
	float DurationSeconds = 0.90f;
};
