#pragma once

#include "Beliefs/BeliefTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefAssociationGrid
{
	static constexpr std::size_t MaxSlots = 64;
	static constexpr std::size_t BinCount = 16;
	std::array<std::uint64_t, BinCount> Bins{};
	std::array<std::uint32_t, MaxSlots> Membership{};
	double OriginX = 0.0;
	double BinsPerMetre = 0.0;
	double MaxMeasurementSigma = 0.0;
	FBeliefTimeUs FirstSample = 0;
	FBeliefTimeUs LastSample = 0;
	bool bIsEnabled = false;
};
}
