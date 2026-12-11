#pragma once

#include "Beliefs/BeliefNavLocation.h"

namespace Nexus::Beliefs
{
struct FBeliefParticle
{
	FBeliefNavLocation Location{};
	double Weight = 0.0;
};
}
