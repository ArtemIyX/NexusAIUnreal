#pragma once

#include "Attention/Data/Structs/AttentionListenerKey.h"
#include "Beliefs/BeliefSettings.h"

namespace Nexus::Perception
{
struct FBeliefHostSettings
{
	Beliefs::FBeliefSettings Runtime{};
	Beliefs::FBeliefAudienceId Audience = 0;
	Attention::FAttentionListenerKey Listener{};
	std::uint64_t VisionEpoch = 0;
	std::size_t MaxHearingCues = 64;
	std::size_t MaxVisionRoutes = 64;
	std::size_t MaxProducerRowsPerFrame = 4096;
	std::size_t MaxPreparedBytes = 2 * 1024 * 1024;
};
}
