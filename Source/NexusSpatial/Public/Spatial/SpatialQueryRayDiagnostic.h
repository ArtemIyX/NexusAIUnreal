#pragma once

#include "Spatial/SpatialQueryKey.h"
#include "Spatial/SpatialRay.h"
#include "Spatial/SpatialRayHit.h"

namespace Nexus::Spatial
{
struct FSpatialQueryRayDiagnostic
{
	FSpatialQueryKey Key;
	FSpatialRay Ray;
	FSpatialRayHit Hit;
};
}
