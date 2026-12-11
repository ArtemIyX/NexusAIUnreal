#pragma once

#include "Beliefs/BeliefEvidence.h"

namespace Nexus::Beliefs
{
struct FBeliefRetainedEvidence
{
	FBeliefEvidenceKey Key;
	FBeliefTimeUs SampleUs;
	EBeliefEvidenceKind Kind;
	std::variant<FBeliefPosition, FBeliefWedge> Estimate;
	double Confidence;
	FBeliefIdentityCue AuthorizedIdentity;
	FBeliefDescriptor Descriptor;
	FBeliefVisualSample VisualSample;
};
}
