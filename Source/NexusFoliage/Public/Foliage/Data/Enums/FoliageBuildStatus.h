#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
enum class EFoliageBuildStatus : std::uint8_t
{
	Ready,
	InvalidInput,
	Capacity,
	UnsupportedVersion,
	CorruptData
};
}
