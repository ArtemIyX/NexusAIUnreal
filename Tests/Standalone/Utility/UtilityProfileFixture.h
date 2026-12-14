#pragma once

#include "Utility/Profile/UtilityProfileDefinition.h"

namespace Nexus::Utility::Tests
{
struct FUtilityProfileFixture
{
	FUtilityProfileFixture() noexcept;
	[[nodiscard]] FUtilityProfileDefinition Definition() const noexcept { return {Settings, Facts, Buckets, Options}; }

	FUtilityProfileSettings Settings;
	std::array<FUtilityProfileFact, 2> Facts;
	std::array<FUtilityProfileBucket, 2> Buckets;
	std::array<FUtilityProfileOption, 2> Options;
};
}
