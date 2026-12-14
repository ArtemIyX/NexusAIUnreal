#pragma once
#include "AIRuntime/RuntimeBeliefs.h"
#include "Beliefs/BeliefNavLocation.h"
#include "Math/Vector.h"
class UWorld;
namespace Nexus::Perception
{
struct FBeliefSearchSample
{
	UWorld* World = nullptr;
	AIRuntime::FRuntimeAudienceKey Audience;
	Beliefs::FBeliefEvidenceKey Key;
	Beliefs::FBeliefNavigationKey Navigation;
	std::uint64_t FoliageRevision = 0;
	Beliefs::FBeliefTimeUs SampleUs = 0;
	Beliefs::FBeliefNavLocation SearchedPoint;
	FVector ObserverEyeCm = FVector::ZeroVector;
	// This reports an explicit search claim; only the runtime's registered authority can confirm absence.
	AIRuntime::EBeliefAbsenceClaim AbsenceClaim = AIRuntime::EBeliefAbsenceClaim::None;
};
}
