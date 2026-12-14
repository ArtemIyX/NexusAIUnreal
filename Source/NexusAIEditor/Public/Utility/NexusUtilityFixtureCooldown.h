#pragma once

#include "CoreMinimal.h"

#include "NexusUtilityFixtureCooldown.generated.h"

USTRUCT()
struct NEXUSAIEDITOR_API FNexusUtilityFixtureCooldown
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 OptionId = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int64 UntilTick = 0;
};
