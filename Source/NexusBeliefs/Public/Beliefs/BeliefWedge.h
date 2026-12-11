#pragma once

#include "Beliefs/BeliefVector.h"

namespace Nexus::Beliefs
{
struct FBeliefWedge
{
	FBeliefVector OriginM{};
	FBeliefVector Direction{};
	double AngularSigmaRad = 0.0;
	double MinRangeM = 0.0;
	double MaxRangeM = 0.0;

	[[nodiscard]] bool operator==(const FBeliefWedge&) const noexcept = default;
};
}
