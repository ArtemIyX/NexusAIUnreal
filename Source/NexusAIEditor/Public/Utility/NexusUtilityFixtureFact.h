#pragma once

#include "CoreMinimal.h"
#include "Utility/Authoring/NexusUtilityFactSource.h"
#include "Utility/Authoring/NexusUtilityFactType.h"
#include "NexusUtilityFixtureFact.generated.h"

USTRUCT()
struct NEXUSAIEDITOR_API FNexusUtilityFixtureFact
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	ENexusUtilityFactType Type = ENexusUtilityFactType::Float32;

	// Use Personality to pin an authored personality input.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	ENexusUtilityFactSource Source = ENexusUtilityFactSource::OwnBody;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	double Value = 0.0;
};
