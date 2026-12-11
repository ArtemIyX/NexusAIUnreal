#pragma once

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefParticleAdmission
{
	std::size_t TrackSlot = 0;
	double Importance = 0.0;
};
}
