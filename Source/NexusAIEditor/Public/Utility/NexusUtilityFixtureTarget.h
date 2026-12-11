#pragma once

#include "CoreMinimal.h"
#include "Utility/NexusUtilityFixtureFact.h"
#include "NexusUtilityFixtureTarget.generated.h"

USTRUCT()
struct NEXUSAIEDITOR_API FNexusUtilityFixtureTarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 SubjectId = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 Generation = 1;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int64 ValidThroughTick = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	TArray<FNexusUtilityFixtureFact> Facts;
};
