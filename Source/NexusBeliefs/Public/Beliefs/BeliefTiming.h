#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefTiming
{
	std::uint64_t UpdateNs = 0;
	std::uint64_t AssociationNs = 0;
	std::uint64_t GaussianNs = 0;
	std::uint64_t PredictionNs = 0;
	std::uint64_t CoverageNs = 0;
	std::uint64_t ModeNs = 0;
};
}
