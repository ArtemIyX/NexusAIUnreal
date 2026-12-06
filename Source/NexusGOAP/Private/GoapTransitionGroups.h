#pragma once

#include "Goap/Data/Structs/GoapCondition.h"
#include "Goap/Data/Structs/GoapLimits.h"
#include "Goap/GoapTypes.h"

#include <array>
#include <span>

namespace Nexus::GOAP
{
struct FGoapAction;

class FGoapTransitionGroups
{
public:
	using FIndex = std::uint16_t;
	static constexpr FIndex NoAlternative = FGoapLimits::MaxActions;

	void Prepare(const std::span<const FGoapAction>& Actions) noexcept;
	[[nodiscard]] bool HasPrepared() const noexcept { return bHasPrepared; }
	[[nodiscard]] bool IsWorthUsing() const noexcept { return bIsWorthUsing; }
	[[nodiscard]] FIndex GetNextAlternative(const FIndex Index) const noexcept { return NextAlternative[Index]; }
	[[nodiscard]] FGoapCondition GetCommonPrecondition(const FIndex Index) const noexcept
	{
		return {CommonTrue[Index], CommonFalse[Index]};
	}
	[[nodiscard]] bool CanSkipAllDuplicates(const FGoapPlanCost Remaining) const noexcept
	{
		return MaxRepeatedCost <= Remaining;
	}
	[[nodiscard]] std::span<const FIndex> GetRepresentatives() const noexcept
	{
		return std::span<const FIndex>{Representatives}.first(RepresentativeCount);
	}

private:
	static constexpr std::size_t TableSize = 2 * FGoapLimits::MaxActions;
	static constexpr std::size_t ProbeLimit = 16;
	using FTable = std::array<FIndex, TableSize>;

	[[nodiscard]] static std::size_t FindSlot(
		const std::span<const FGoapAction>& Actions, const FGoapAction& Action, const FTable& Table) noexcept;
	[[nodiscard]] static bool HasSameTransition(const FGoapAction& Left, const FGoapAction& Right) noexcept;

	std::array<FIndex, FGoapLimits::MaxActions> Representatives;
	std::array<FIndex, FGoapLimits::MaxActions> NextAlternative;
	std::array<FGoapFactMask, FGoapLimits::MaxActions> CommonTrue;
	std::array<FGoapFactMask, FGoapLimits::MaxActions> CommonFalse;
	std::size_t RepresentativeCount = 0;
	FGoapActionCost MaxRepeatedCost = 0;
	bool bHasPrepared = false;
	bool bIsWorthUsing = false;
};
}
