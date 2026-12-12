#pragma once

#include "Spatial/SpatialPoint.h"

namespace Nexus::Spatial
{
struct FSpatialObservationSample
{
	FSpatialPoint Aim;
	double Weight = 1.0;
};
}
