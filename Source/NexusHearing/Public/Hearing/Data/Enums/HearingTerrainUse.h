#pragma once

#include <cstdint>

namespace Nexus::Hearing
{
enum class EHearingTerrainUse : std::uint8_t
{
	NotEvaluated,
	Flat,
	Vertical,
	HorizonClear,
	HorizonBlocked,
	CertifiedClear,
	Missing,
	Provisional,
	MissingFallback,
	ProvisionalFallback,
};
}
