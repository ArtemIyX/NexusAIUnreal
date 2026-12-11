#pragma once

#include "Beliefs/BeliefTypes.h"

#include <span>

namespace Nexus::Beliefs
{
struct FBeliefEvidence;

struct FBeliefUpdate
{
	FBeliefTimeUs NowUs = 0;
	std::span<const FBeliefEvidence> Evidence{};
};
}
