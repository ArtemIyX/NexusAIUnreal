#pragma once

#include "Beliefs/BeliefTypes.h"

#include <span>

namespace Nexus::Beliefs
{
class IBeliefNavigation;
struct FBeliefCoverageSample;
struct FBeliefEvidence;

struct FBeliefUpdate
{
	FBeliefTimeUs NowUs = 0;
	std::span<const FBeliefEvidence> Evidence{};
	const IBeliefNavigation* Navigation = nullptr;
	// Independent coverage provider output for this update. Missing, stale, and mismatched rows are unknown.
	std::span<const FBeliefCoverageSample> Coverage{};
};
}
