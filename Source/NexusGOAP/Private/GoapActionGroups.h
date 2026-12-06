#pragma once

#include "Goap/Data/Structs/GoapLimits.h"
#include "Goap/GoapTypes.h"

#include <array>
#include <span>

namespace Nexus::GOAP
{
struct FGoapAction;
struct FGoapRequest;

class FGoapActionGroups
{
public:
	using FIndex = std::uint16_t;

	explicit FGoapActionGroups(const std::span<const FGoapAction>& Actions) noexcept;
	[[nodiscard]] static bool ShouldPrepare(const FGoapRequest& Request) noexcept;
	[[nodiscard]] bool IsWorthUsing() const noexcept { return bIsWorthUsing; }
	[[nodiscard]] bool IsDuplicate(std::size_t Index) const noexcept { return Duplicates[Index]; }
	[[nodiscard]] bool CanSkipAllDuplicates(FGoapPlanCost Remaining) const noexcept
	{
		return MaxDuplicateCost <= Remaining;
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
	[[nodiscard]] static bool IsEquivalent(const FGoapAction& Left, const FGoapAction& Right) noexcept;

	std::array<FIndex, FGoapLimits::MaxActions> Representatives;
	std::array<bool, FGoapLimits::MaxActions> Duplicates;
	std::size_t RepresentativeCount = 0;
	FGoapActionCost MaxDuplicateCost = 0;
	bool bIsWorthUsing = false;
};
}
