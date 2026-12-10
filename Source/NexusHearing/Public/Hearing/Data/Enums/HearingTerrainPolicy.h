#pragma once

#include <cstdint>

namespace Nexus::Hearing
{
enum class EHearingTerrainPolicy : std::uint8_t
{
	Flat,
	RequireComplete,
	FallbackToDistance,
};
}
