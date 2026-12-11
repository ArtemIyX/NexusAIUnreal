#pragma once

#include "Beliefs/BeliefEvidence.h"
#include "Perception/Beliefs/BeliefAcousticKey.h"

#include <optional>

namespace Nexus::Perception
{
struct FBeliefPendingHearing
{
	FBeliefAcousticKey Key{};
	Beliefs::FBeliefEvidence Evidence{};
	std::optional<Beliefs::FBeliefTimeUs> ReleasedUs{};
	bool bIsClosed = false;
};
}
