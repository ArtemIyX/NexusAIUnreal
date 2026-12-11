#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityFactSource : std::uint8_t
{
	OwnBody,
	SanitizedTarget,
	Personality,
};
}
