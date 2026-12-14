#pragma once

#include "Attention/Data/Structs/AttentionCategory.h"
#include "Attention/Data/Structs/AttentionLatency.h"

#include <span>

namespace Nexus::Attention
{
// Prepare copies the category span. The host assigns a newer revision whenever it
// substitutes a distinct profile in a listener binding.
struct FAttentionProfile
{
	FAttentionRevision Revision = 1;
	std::span<const FAttentionCategory> Categories;
	double NoticeThreshold = 0.15;
	double RelaxedOrientThreshold = 0.35;
	double CombatOrientThreshold = 0.75;
	double FocusConeCosine = 0.5;
	double FocusInsideBonus = 0.5;
	double FocusOutsidePenalty = 0.7;
	FAttentionTimeUs HabituationRecoveryUs = 45'000'000;
	FAttentionLatency ReflexLatency{100'000, 250'000};
	FAttentionLatency CognitiveLatency{300'000, 1'000'000};
	std::size_t NearInboxSlots = 16;
	std::size_t FarInboxSlots = 4;
	bool bIsFarCognitiveEnabled = true;
};
}
