#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionCue;
struct FAttentionSnapshot;

struct FAttentionScoreRequest
{
	const FAttentionSnapshot& Snapshot;
	const FAttentionCue& Cue;
	FAttentionHabituation Habituation = 0;
};
}
