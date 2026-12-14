#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Enums/AttentionQuadrant.h"
#include "Attention/Data/Structs/AttentionCueKey.h"
#include "Attention/Data/Structs/AttentionListenerKey.h"

namespace Nexus::Attention
{
struct FAttentionReflex
{
	FAttentionListenerKey Listener;
	FAttentionCueKey Cue;
	FAttentionTimeUs ArrivalUs = 0;
	FAttentionTimeUs ReadyUs = 0;
	EAttentionBand Band = EAttentionBand::None;
	EAttentionQuadrant Quadrant = EAttentionQuadrant::Unknown;
	double Salience = 0.0;
	bool bMayInterrupt = false;

	[[nodiscard]] bool operator==(const FAttentionReflex&) const noexcept = default;
};
}
