#pragma once

#include "Beliefs/BeliefEvidenceKey.h"
#include "Beliefs/BeliefPosition.h"
#include "Beliefs/BeliefProvenance.h"
#include "Beliefs/BeliefTrackHandle.h"
#include "Beliefs/BeliefTrackState.h"

namespace Nexus::Beliefs
{
struct FBeliefTrack
{
	FBeliefTrackHandle Handle{};
	EBeliefTrackState State = EBeliefTrackState::None;
	FBeliefPosition Position{};
	double Confidence = 0.0;
	FBeliefTimeUs LatestSampleUs = 0;
	FBeliefEvidenceKey LatestSource{};
	FBeliefIdentityCue Identity = 0;
	FBeliefDescriptor Descriptor = 0;
	FBeliefVector VelocityMps{};
	EBeliefProvenance Provenance = EBeliefProvenance::None;
};
}
