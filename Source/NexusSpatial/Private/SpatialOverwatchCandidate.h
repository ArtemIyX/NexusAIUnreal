#pragma once

#include "Spatial/SpatialQueryKey.h"
#include "Spatial/SpatialPoint.h"

namespace Nexus::Spatial
{
struct FSpatialOverwatchCandidate
{
	FSpatialQueryKey Key;
	FSpatialPoint Position;
	double SquaredDistance = 0.0;
	bool bFacesObservation = false;
};
}
