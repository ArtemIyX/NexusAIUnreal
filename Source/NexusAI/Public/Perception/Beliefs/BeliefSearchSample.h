#pragma once

#include "Beliefs/BeliefEvidenceKey.h"
#include "Beliefs/BeliefNavLocation.h"
#include "Beliefs/BeliefTypes.h"
#include "Math/Vector.h"

class UWorld;

namespace Nexus::Perception
{
struct FBeliefSearchSample
{
	UWorld* World = nullptr;
	Beliefs::FBeliefAudienceId Audience = 0;
	Beliefs::FBeliefEvidenceKey Key{};
	std::uint64_t NavigationRevision = 0;
	std::uint64_t FoliageRevision = 0;
	Beliefs::FBeliefTimeUs SampleUs = 0;
	Beliefs::FBeliefNavLocation SearchedPoint{};
	FVector ObserverEyeCm = FVector::ZeroVector;
	// Supplied by an explicit search observation. Empty detection arrays cannot set this flag.
	bool bHasConfirmedAbsence = false;
};
}
