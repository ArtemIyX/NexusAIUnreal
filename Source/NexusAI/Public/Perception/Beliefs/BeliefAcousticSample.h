#pragma once

#include "Perception/Beliefs/BeliefAcousticKey.h"
#include "Math/Vector.h"

#include <optional>

namespace Nexus::Perception
{
struct FBeliefAcousticSample
{
	FBeliefAcousticKey Key{};
	FVector SampledListenerCm = FVector::ZeroVector;
	// Physical propagation endpoint from the same sample. Missing localization stays unknown.
	std::optional<FVector> PerceivedEndpointCm{};
	Attention::FAttentionTimeUs SampleUs = 0;
	Attention::FAttentionTimeUs ReceptionUs = 0;
	double SnrDb = 0.0;
};
}
