#pragma once

#include "Beliefs/BeliefCoverageKind.h"
#include "Beliefs/BeliefEvidenceKey.h"
#include "Beliefs/BeliefTypes.h"
#include "Beliefs/BeliefVector.h"

namespace Nexus::Beliefs
{
struct FBeliefCoverageSample
{
	FBeliefAudienceId Audience = 0;
	FBeliefEvidenceKey Key{};
	std::uint64_t NavigationRevision = 0;
	std::uint64_t NavNode = 0;
	std::uint64_t NavRegion = 0;
	FBeliefTimeUs SampleUs = 0;
	FBeliefVector CentreM{};
	double RadiusM = 0.0;
	double Strength = 0.0;
	EBeliefCoverageKind Kind = EBeliefCoverageKind::Unknown;

	[[nodiscard]] bool operator==(const FBeliefCoverageSample&) const noexcept = default;
};
}
