#pragma once

#include "Beliefs/BeliefCoverageKind.h"
#include "Math/Vector.h"

namespace Nexus::Perception
{
struct FBeliefCoverageProbe
{
	FVector Origin = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	double Strength = 0.0;
	Beliefs::EBeliefCoverageKind Kind = Beliefs::EBeliefCoverageKind::Unknown;
	bool bIsPopulated = false;
};
}
