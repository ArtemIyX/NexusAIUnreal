#pragma once

#include "GoapBenchmarkCase.h"

#include "Goap/GoapAction.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace NexusGOAP::Tests
{
class FGoapBenchmarkFixture
{
public:
	FGoapBenchmarkFixture();

	static constexpr std::size_t CaseCount = 11;
	[[nodiscard]] std::array<FGoapBenchmarkCase, CaseCount> MakeCases() const;

private:
	static constexpr std::size_t BranchFacts = 10;
	static constexpr std::size_t WeightedFacts = 8;
	static constexpr std::size_t WideActions = 67;
	static constexpr std::size_t ChainDepth = FGoapLimits::MaxSupportedDepth;
	static constexpr FGoapFactMask ChainStart = 1;
	static constexpr FGoapFactMask ChainGoal = ChainStart << ChainDepth;
	static constexpr FGoapFactMask DecoyRequirement = ChainGoal << 1;

	std::array<FGoapAction, FGoapLimits::MaxActions> ChainActions{};
	std::array<FGoapAction, BranchFacts> BranchActions{};
	std::array<FGoapAction, WeightedFacts> WeightedActions{};
	std::array<FGoapAction, WideActions> WideBranchActions{};
};
}

#endif
