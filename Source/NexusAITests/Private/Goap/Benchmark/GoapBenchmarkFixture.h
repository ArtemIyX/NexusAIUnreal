#pragma once

#include "GoapBenchmarkCase.h"

#include "Goap/Data/Structs/GoapAction.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapBenchmarkFixture
{
public:
	FGoapBenchmarkFixture();

	static constexpr std::size_t CaseCount = 14;
	[[nodiscard]] std::array<FGoapBenchmarkCase, CaseCount> MakeCases() const;

private:
	static constexpr std::size_t BranchFacts = 10;
	static constexpr std::size_t WeightedFacts = 8;
	static constexpr std::size_t WideActions = 67;
	static constexpr std::size_t ChainDepth = FGoapLimits::MaxSupportedDepth;
	static constexpr FGoapFactMask ChainStart = 1;
	static constexpr FGoapFactMask ChainGoal = ChainStart << ChainDepth;
	static constexpr FGoapFactMask DecoyRequirement = ChainGoal << 1;
	static constexpr std::array<FGoapFactMask, 3> ContextFacts{
		FGoapFactMask{1} << 20, FGoapFactMask{1} << 40, FGoapFactMask{1} << 63};
	static constexpr FGoapFactMask AllContext = ContextFacts[0] | ContextFacts[1] | ContextFacts[2];

	void InitializeTransitionCases() noexcept;

	std::array<FGoapAction, FGoapLimits::MaxActions> ChainActions{};
	std::array<FGoapAction, BranchFacts> BranchActions{};
	std::array<FGoapAction, WeightedFacts> WeightedActions{};
	std::array<FGoapAction, WideActions> WideBranchActions{};
	std::array<FGoapAction, WideActions> ContextAlternatives{};
	std::array<FGoapAction, WideActions> MutableAlternatives{};
	std::array<FGoapAction, WideActions> UniqueRootActions{};
};
}

#endif
