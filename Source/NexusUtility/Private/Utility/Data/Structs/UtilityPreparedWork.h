#pragma once

#include "Utility/Data/Enums/UtilityCandidateDisposition.h"
#include "Utility/UtilityTypes.h"

#include <array>

namespace Nexus::Utility
{
struct FUtilityPreparedWork
{
	static constexpr FUtilityIndex LaneCount = 4;
	using FMask = std::array<bool, LaneCount>;
	using FValues = std::array<FUtilityScore, LaneCount>;

	FMask Active{};
	FValues Product{};
	std::array<EUtilityCandidateDisposition, LaneCount> Dispositions{};
};
}
