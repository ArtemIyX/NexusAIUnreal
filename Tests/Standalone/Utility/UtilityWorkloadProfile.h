#pragma once

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/UtilityTypes.h"

#include <array>

namespace Nexus::Utility::Tests
{
struct FUtilityWorkloadProfile
{
	static constexpr FUtilityIndex CandidateCount = 20;
	static constexpr FUtilityIndex ConsiderationsPerCandidate = 4;
	static constexpr FUtilityIndex CurveSampleCount = 64;
	static constexpr FUtilityIndex ValueCount = CandidateCount * ConsiderationsPerCandidate;

	explicit FUtilityWorkloadProfile(bool bUseCurve) noexcept;

	std::array<FUtilityBucket, 3> Buckets{{{3, 5.0 / 7.0}, {2, 0.125}, {1, 0.0}}};
	std::array<FUtilityValue, CurveSampleCount> Curve{};
	bool bHasCurve = false;
};
}
