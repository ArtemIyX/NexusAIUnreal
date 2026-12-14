#pragma once

#include "Math/Vector.h"
#include "UObject/ObjectMacros.h"
#include "SpatialPreviewObservationSample.generated.h"

USTRUCT()
struct FSpatialPreviewObservationSample
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Overwatch", meta = (Units = "cm"))
	FVector Offset = FVector(400.0, 0.0, 65.0);

	UPROPERTY(EditAnywhere, Category = "Overwatch")
	double Weight = 1.0;
};
