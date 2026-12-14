#pragma once

#include "Spatial/SpatialPreviewDrawKind.h"
#include "Spatial/SpatialQueryDisposition.h"
#include "Spatial/SpatialQueryKey.h"
#include "Math/Vector.h"

namespace Nexus::Spatial::Editor
{
struct FSpatialPreviewDrawRecord
{
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	ESpatialPreviewDrawKind Kind = ESpatialPreviewDrawKind::Candidate;
	ESpatialQueryDisposition Disposition = ESpatialQueryDisposition::Pending;
	FSpatialQueryKey Key;
	double Score = 0.0;
	double PathCost = 0.0;
};
}
