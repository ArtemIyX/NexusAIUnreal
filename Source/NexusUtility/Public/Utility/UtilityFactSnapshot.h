#pragma once

#include "Utility/Profile/UtilityProfileLimits.h"

#include <array>
#include <optional>

namespace Nexus::Utility
{
class FUtilityRuntimeProfile;

class FUtilityFactSnapshot
{
public:
	[[nodiscard]] std::uint64_t GetSchemaFingerprint() const noexcept { return Schema; }

	// The index is in the cooked profile's fact order. An authored default is available for scoring.
	[[nodiscard]] std::optional<double> Read(FUtilityIndex Index) const noexcept
	{
		return Index < Values.size() ? Values[Index] : std::nullopt;
	}

	// Gates require supplied data even when a scoring default exists.
	[[nodiscard]] bool HasExplicitSample(FUtilityIndex Index) const noexcept
	{
		return Index < bIsExplicit.size() && bIsExplicit[Index];
	}

private:
	friend class FUtilityRuntimeProfile;
	friend class FUtilityDecisionCaptureCodec;

	std::array<std::optional<double>, FUtilityProfileLimits::MaxFacts> Values;
	std::array<bool, FUtilityProfileLimits::MaxFacts> bIsExplicit{};
	std::uint64_t Schema = 0;
};
}
