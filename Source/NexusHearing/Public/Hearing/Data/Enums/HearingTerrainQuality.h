#pragma once

#include <cstdint>

namespace Nexus::Hearing
{
enum class EHearingTerrainQuality : std::uint8_t
{
	Missing,
	Provisional,
	CompleteHorizon,
	CertifiedClear,
};
}
