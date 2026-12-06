#pragma once

#include "Hfsm/Data/Structs/HfsmTransition.h"

#include <span>

namespace Nexus::HFSM
{
struct FHfsmTransitionOrder
{
	[[nodiscard]] bool operator()(const FHfsmTransitionId LeftId, const FHfsmTransitionId RightId) const noexcept
	{
		const FHfsmTransition& Left = Transitions[LeftId];
		const FHfsmTransition& Right = Transitions[RightId];
		if (Left.Source != Right.Source)
		{
			return Left.Source < Right.Source;
		}
		if (Left.Priority != Right.Priority)
		{
			return Left.Priority > Right.Priority;
		}
		return LeftId < RightId;
	}

	std::span<const FHfsmTransition> Transitions;
};
}
