#pragma once

#include "CoreMinimal.h"

#include "NexusUtilityBucket.generated.h"

USTRUCT()
struct NEXUSAI_API FNexusUtilityBucket
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	FName Name;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 Rank = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	double ActivationThreshold = 0.0;
};
