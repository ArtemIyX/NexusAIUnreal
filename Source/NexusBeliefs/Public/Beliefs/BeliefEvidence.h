#pragma once

#include "Beliefs/BeliefEvidenceKey.h"
#include "Beliefs/BeliefEvidenceKind.h"
#include "Beliefs/BeliefPosition.h"
#include "Beliefs/BeliefTypes.h"
#include "Beliefs/BeliefVisualSample.h"
#include "Beliefs/BeliefWedge.h"

#include <variant>

namespace Nexus::Beliefs
{
struct FBeliefEvidence
{
	FBeliefAudienceId Audience = 0;
	FBeliefEvidenceKey Key{};
	FBeliefTimeUs SampleUs = 0;
	FBeliefTimeUs DeliveryUs = 0;
	EBeliefEvidenceKind Kind = EBeliefEvidenceKind::Report;
	std::variant<FBeliefPosition, FBeliefWedge> Estimate{};
	double Confidence = 1.0;
	FBeliefIdentityCue AuthorizedIdentity = 0;
	FBeliefDescriptor Descriptor = 0;
	FBeliefVisualSample VisualSample{};

	[[nodiscard]] bool operator==(const FBeliefEvidence&) const noexcept = default;
};
}
