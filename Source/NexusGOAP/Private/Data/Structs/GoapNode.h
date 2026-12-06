#pragma once

#include "Goap/GoapWorkspace.h"
#include "Goap/Data/Structs/GoapLimits.h"

namespace Nexus::GOAP
{
struct FGoapWorkspace::FNode
{
	static constexpr std::size_t IndexBits = 10;
	static constexpr std::size_t DepthBits = 4;
	static constexpr std::size_t CostShift = IndexBits + DepthBits;
	static constexpr std::uint64_t DepthMask = (1ULL << DepthBits) - 1;
	static_assert(FGoapLimits::MaxSupportedNodes <= (std::size_t{1} << IndexBits));
	static_assert(FGoapLimits::MaxSupportedDepth <= DepthMask);
	static_assert(FGoapLimits::MaxSupportedDepth * FGoapPlanCost{std::numeric_limits<FGoapActionCost>::max()}
				  <= (std::numeric_limits<FGoapPlanCost>::max() >> CostShift));

	[[nodiscard]] static constexpr std::uint64_t PackPriority(FGoapPlanCost Cost, std::size_t Depth) noexcept
	{
		return (Cost << CostShift) | (std::uint64_t{Depth} << IndexBits);
	}

	[[nodiscard]] constexpr FGoapPlanCost GetCost() const noexcept { return Priority >> CostShift; }
	[[nodiscard]] constexpr std::size_t GetDepth() const noexcept { return (Priority >> IndexBits) & DepthMask; }

	FGoapFactMask State = 0;
	// Admission index is added by Admit after the cost and depth have been packed.
	std::uint64_t Priority = 0;
	FGoapActionId ActionId = 0;
	FIndex ParentIndex = NoNode;
	FIndex VisitedSlot = NoNode;
};
}
