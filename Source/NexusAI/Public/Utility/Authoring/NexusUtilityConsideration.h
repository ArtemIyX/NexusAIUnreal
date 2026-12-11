#pragma once

#include "CoreMinimal.h"
#include "Utility/Authoring/NexusUtilityCurveShape.h"
#include "Curves/CurveFloat.h"
#include "NexusUtilityConsideration.generated.h"

USTRUCT()
struct NEXUSAI_API FNexusUtilityConsideration
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 FactId = 0;

	// Bounds use the units of the referenced fact.
	UPROPERTY(EditAnywhere, Category = "Utility")
	float Minimum = 0.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float Maximum = 1.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityCurveShape CurveShape = ENexusUtilityCurveShape::Linear;

	// Custom keys use a normalized time and value of 0 to 1.
	UPROPERTY(EditAnywhere, Category = "Utility", meta = (EditCondition = "CurveShape == ENexusUtilityCurveShape::Custom"))
	FRuntimeFloatCurve Curve;
};
