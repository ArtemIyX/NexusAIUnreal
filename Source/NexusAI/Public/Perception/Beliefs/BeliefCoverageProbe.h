#pragma once
#include "AIRuntime/RuntimeBeliefs.h"
#include "Math/Vector.h"
namespace Nexus::Perception
{
struct FBeliefCoverageProbe
{
	FVector Origin = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	AIRuntime::EBeliefSolidFact Solid = AIRuntime::EBeliefSolidFact::Unknown;
	Foliage::ETransmittanceStatus MediaStatus = Foliage::ETransmittanceStatus::Unavailable;
	std::uint64_t QuerySequence = 0, MediaRevision = 0, MediaSequence = 0;
	double Transmittance = 0;
	bool bIsPopulated = false;
};
}
