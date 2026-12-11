#pragma once

#include "Beliefs/BeliefNavLocation.h"

#include <array>
#include <cstddef>

namespace Nexus::Perception
{
struct FBeliefRecastNode
{
	static constexpr std::size_t MaxNeighbours = 4;
	Beliefs::FBeliefNavLocation Location{};
	std::array<std::size_t, MaxNeighbours> Neighbours{};
	std::size_t Count = 0;
	std::size_t Parent = 0;
	std::uint64_t NativeRef = 0;
	bool bIsKnown = false;
};
}
