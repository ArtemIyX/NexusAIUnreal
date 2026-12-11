#pragma once

#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageCookLimits
{
	std::size_t MaxProfiles = 256;
	std::size_t MaxInstances = 8192;
	std::size_t MaxTiles = 256;
	std::size_t MaxBytes = 4 * 1024 * 1024;
};
}
