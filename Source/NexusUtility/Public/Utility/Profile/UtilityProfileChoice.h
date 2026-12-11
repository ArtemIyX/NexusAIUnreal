#pragma once

#include "Utility/Data/Structs/UtilityRequest.h"
#include "Utility/Data/Structs/UtilityResult.h"
#include "Utility/Profile/UtilityProfileSettings.h"

namespace Nexus::Utility
{
class FUtilityProfileChoice
{
public:
	// Consumes the matching result and diagnostics. Commitment is applied to the sampled candidate too.
	[[nodiscard]] static NEXUSUTILITY_API FUtilityResult Select(
		const FUtilityRequest& Request, const FUtilityProfileSettings& Settings, std::uint64_t Seed,
		FUtilityResult Result) noexcept;

private:
	[[nodiscard]] static double Draw(std::uint64_t Seed) noexcept;
};
}
