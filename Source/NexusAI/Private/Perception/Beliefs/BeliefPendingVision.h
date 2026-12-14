#pragma once

#include "Beliefs/BeliefEvidence.h"

namespace Nexus::Perception
{
struct FBeliefPendingVision
{
	Beliefs::FBeliefEvidence Evidence{};
	Beliefs::FBeliefTimeUs ExpiresUs = 0;
	bool bIsDelivered = false;
	bool bIsEligible = false;
};
}
