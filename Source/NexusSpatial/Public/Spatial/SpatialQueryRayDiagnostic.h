#pragma once

#include "Spatial/SpatialQueryKey.h"
#include "Spatial/SpatialRay.h"
#include "Spatial/SpatialRayHit.h"
#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryRayDiagnostic
{
	FSpatialQueryKey Key;
	FSpatialRay Ray;
	FSpatialRayHit Hit;
	std::size_t SampleIndex = static_cast<std::size_t>(-1);
};
}
