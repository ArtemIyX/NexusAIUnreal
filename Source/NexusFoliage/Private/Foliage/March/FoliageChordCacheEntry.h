#pragma once

#include "Geometry/FoliageRayChord.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageChordCacheEntry
{
	std::size_t InstanceIndex;
	FFoliageRayChord Chord;
};
}
