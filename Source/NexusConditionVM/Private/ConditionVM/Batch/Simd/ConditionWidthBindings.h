#pragma once

#include <array>
#include <cstddef>

namespace Nexus::ConditionVM
{
template <std::size_t LaneCount> struct TConditionWidthBindings
{
	using FBases = std::array<const std::byte*, LaneCount>;

	FBases Agent;
	FBases Squad;
	bool bHasSharedSquad = false;
};
}
