#pragma once

#include "CoreMinimal.h"
#include "Utility/Authoring/NexusUtilityGateComparison.h"
#include "NexusUtilityGateClause.generated.h"

USTRUCT()
struct NEXUSAI_API FNexusUtilityGateClause
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 FactId = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityGateComparison Comparison = ENexusUtilityGateComparison::Equal;

	// Use 0 or 1 for a Boolean fact and an integral value for an Int32 fact.
	UPROPERTY(EditAnywhere, Category = "Utility")
	double Operand = 0.0;
};
