#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Structs/AttentionCueKey.h"
#include "Attention/Data/Structs/AttentionListenerKey.h"

namespace Nexus::Attention
{
struct FAttentionCognitive
{
	FAttentionListenerKey Listener;
	FAttentionCueKey Cue;
	FAttentionTimeUs ArrivalUs = 0;
	FAttentionTimeUs ReadyUs = 0;
	EAttentionBand Band = EAttentionBand::None;
	double Salience = 0.0;

	[[nodiscard]] bool operator==(const FAttentionCognitive&) const noexcept = default;
};
}
