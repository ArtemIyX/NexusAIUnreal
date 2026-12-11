#pragma once

#include "CoreMinimal.h"

#include "NexusUtilityFixtureChoice.generated.h"

USTRUCT()
struct NEXUSAIEDITOR_API FNexusUtilityFixtureChoice
{
	GENERATED_BODY()

	// Zero allows an omitted winner. Order entries require a positive option ID.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 OptionId = 0;

	// Zero identifies a target-free choice.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 SubjectId = 0;
};
