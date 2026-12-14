#pragma once

#include "Attention/Data/Structs/AttentionCueKey.h"
#include "Attention/Data/Structs/AttentionListenerKey.h"

namespace Nexus::Perception
{
struct FBeliefAcousticKey
{
	Attention::FAttentionListenerKey Listener{};
	Attention::FAttentionCueKey Cue{};
	Attention::FAttentionTimeUs ArrivalUs = 0;

	[[nodiscard]] bool operator==(const FBeliefAcousticKey&) const noexcept = default;
};
}
