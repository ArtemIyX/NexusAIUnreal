#include "VisionFixture.h"

#include <algorithm>
#include <iostream>

namespace Nexus::Vision::Tests
{
FVisionFixture::FVisionFixture(const std::size_t ObserverCount, const std::size_t TargetCount)
	: Profile(MakeProfile(ObserverCount, TargetCount))
	, Observers(ObserverCount)
	, Targets(TargetCount)
	, References(TargetCount)
{
	for (std::size_t Index = 0; Index < Targets.size(); ++Index)
	{
		FVisionTarget& Target = Targets[Index];
		Target.Entity = {ObserverCount + Index + 1U, 1};
		Target.Points[0] = {30.0 + static_cast<double>(Index % 100U) * 0.1, 0.0, 0.0};
		Target.Points[1] = {Target.Points[0].X, 0.0, 0.6};
		References[Index] = {Target.Entity, Index};
	}
	for (std::size_t Index = 0; Index < Observers.size(); ++Index)
	{
		Observers[Index].Entity = {Index + 1U, 1};
		Observers[Index].Audience = Index + 1U;
		Observers[Index].Nearby = References;
	}
}

FVisionFixture::~FVisionFixture()
{
	while (Vision.Shutdown(Port) == EVisionStatus::Pending)
	{
	}
}

bool FVisionFixture::Prepare(const std::size_t AdapterCapacity)
{
	return Vision.Prepare(Profile) == EVisionStatus::Ok
		&& Port.Prepare(AdapterCapacity == 0 ? Profile.Limits.MaxOutstandingBatches : AdapterCapacity,
			Profile.Limits.MaxRaysPerFrame);
}

EVisionStatus FVisionFixture::Tick(const FVisionTimeUs AtUs, FVisionTiming* const Timing) noexcept
{
	return Vision.Update({++Frame, AtUs, Observers, Targets, Timing}, Port);
}

bool FVisionFixture::Require(const bool bIsTrue, const char* const Message)
{
	if (!bIsTrue)
	{
		std::cerr << Message << '\n';
	}
	return bIsTrue;
}

FVisionProfile FVisionFixture::MakeProfile(const std::size_t Observers, const std::size_t Targets) noexcept
{
	FVisionProfile Settings;
	Settings.Limits.MaxObservers = std::max<std::size_t>(1, Observers);
	Settings.Limits.MaxTargets = std::max<std::size_t>(1, Targets);
	Settings.Limits.MaxPairs = std::max<std::size_t>(1, Observers * std::min(Targets, Settings.NearCandidates));
	Settings.Limits.MaxCandidateVisits = std::max<std::size_t>(1, Observers * Targets);
	Settings.Limits.MaxRaysPerFrame = std::max<std::size_t>(1, Settings.Limits.MaxPairs * 2);
	Settings.Limits.EngagedReserve = Settings.Limits.MaxRaysPerFrame / 2;
	return Settings;
}
}
