#pragma once

#include "Beliefs/BeliefTypes.h"

#include <span>

namespace Nexus::Beliefs
{
class IBeliefNavigation;
struct FBeliefCoverageSample;
struct FBeliefTiming;
}
namespace Nexus::Attention
{
struct FAttentionCognitive;
}
namespace Nexus::Vision
{
struct FVisionObservation;
}

namespace Nexus::Perception
{
struct FBeliefHostFrame
{
	Beliefs::FBeliefTimeUs NowUs = 0;
	std::span<const Vision::FVisionObservation> Observations{};
	std::span<const Attention::FAttentionCognitive> Released{};
	std::uint64_t VisionEpoch = 0;
	const Beliefs::IBeliefNavigation* Navigation = nullptr;
	std::span<const Beliefs::FBeliefCoverageSample> Coverage{};
	Beliefs::FBeliefTiming* RuntimeTiming = nullptr;
};
}
