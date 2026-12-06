#pragma once

#include <cstddef>

namespace Nexus::GOAP
{
struct FGoapCounters
{
	std::size_t AdmittedNodes = 0;
	std::size_t ExpandedNodes = 0;
	std::size_t StaleNodesPopped = 0;
	std::size_t CostPrunedTransitions = 0;
	std::size_t DepthCappedNodes = 0;
};
}
