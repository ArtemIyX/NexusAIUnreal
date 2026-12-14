#pragma once

#include "BeliefParticle.h"
#include "BeliefRetainedEvidence.h"
#include "BeliefTrackRecord.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefCoverageSample.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefReappearance.h"
#include "Beliefs/BeliefTiming.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Beliefs
{
struct FBeliefSettings;

struct FBeliefState
{
	static constexpr std::size_t MaxModes = 4;
	RuntimeSupport::FBuffer<FBeliefParticle> Particles;
	RuntimeSupport::FBuffer<std::size_t> BlockOwners;
	RuntimeSupport::FBuffer<FBeliefMode> Modes;
	RuntimeSupport::FBuffer<FBeliefReappearance> Reappearance;
	RuntimeSupport::FBuffer<FBeliefCoverageSample> SeenCoverage;
	std::uint64_t NavigationRevision = 0;
	RuntimeSupport::FBuffer<FBeliefTrackRecord> Slots;
	RuntimeSupport::FBuffer<FBeliefTrack> Published;
	RuntimeSupport::FBuffer<FBeliefRetainedEvidence> Seen;
	FBeliefTimeUs OldestEvidenceUs = 0;
	RuntimeSupport::FBuffer<FBeliefTransition> Transitions;
	FBeliefCounters Counters{};
	FBeliefGeneration LastGeneration = 0;
	FBeliefTimeUs NowUs = 0;
	bool bHasUpdated = false;
	bool bMeasuresTiming = false;
	bool bPublishesReappearance = false;
	FBeliefTiming Timing{};

	[[nodiscard]] bool TryPrepare(const FBeliefSettings& Settings) noexcept;
	[[nodiscard]] bool Stage(const FBeliefState& Active) noexcept;
};
}
