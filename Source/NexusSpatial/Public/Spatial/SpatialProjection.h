#pragma once

#include "Spatial/SpatialPoint.h"

namespace Nexus::Spatial
{
struct FSpatialProjection
{
	FSpatialPoint Position;
	double MaxDistance = 0.0;
};
}
