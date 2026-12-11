#pragma once

#include "Beliefs/BeliefVector.h"

namespace Nexus::Beliefs
{
struct FBeliefPosition
{
	FBeliefVector MeanM{};
	double SigmaM = 1.0;

	[[nodiscard]] bool operator==(const FBeliefPosition&) const noexcept = default;
};
}
