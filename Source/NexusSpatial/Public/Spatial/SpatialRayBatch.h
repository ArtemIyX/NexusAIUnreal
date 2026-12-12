#pragma once

#include "Spatial/SpatialRay.h"
#include "Spatial/SpatialRevision.h"
#include <span>

namespace Nexus::Spatial
{
struct FSpatialRayBatch
{
	FSpatialRevision Revision;
	std::span<const FSpatialRay> Rays;
};
}
