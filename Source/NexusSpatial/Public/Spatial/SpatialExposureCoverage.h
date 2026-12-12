#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialExposureCoverage : std::uint8_t
{
	StaticFallback,
	Complete,
	Incomplete,
};
}
