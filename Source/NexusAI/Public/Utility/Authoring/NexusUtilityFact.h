#pragma once

#include "CoreMinimal.h"
#include "Utility/Authoring/NexusUtilityFactSource.h"
#include "Utility/Authoring/NexusUtilityFactType.h"
#include "Utility/Authoring/NexusUtilityFactUnit.h"
#include "NexusUtilityFact.generated.h"

USTRUCT()
struct NEXUSAI_API FNexusUtilityFact
{
	GENERATED_BODY()

	// Stable positive ID referenced by enter gates and considerations.
	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	FName Name;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityFactType Type = ENexusUtilityFactType::Float32;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityFactUnit Unit = ENexusUtilityFactUnit::Fraction;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityFactSource Source = ENexusUtilityFactSource::OwnBody;

	UPROPERTY(EditAnywhere, Category = "Utility")
	double Minimum = 0.0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	double Maximum = 1.0;

	// Safety facts can only appear in enter gates.
	UPROPERTY(EditAnywhere, Category = "Utility")
	bool bIsSafety = false;

	// A default supplies a scoring value. An enter gate requires an explicit sample.
	UPROPERTY(EditAnywhere, Category = "Utility")
	bool bHasDefault = false;

	UPROPERTY(EditAnywhere, Category = "Utility", meta = (EditCondition = "bHasDefault"))
	double DefaultValue = 0.0;
};
