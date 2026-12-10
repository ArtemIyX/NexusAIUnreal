#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionDirection;
struct FAttentionProfile;
struct FAttentionSnapshot;

struct FAttentionScoringContext
{
	const FAttentionProfile& Profile;
	const FAttentionSnapshot& Snapshot;
	const FAttentionDirection* Heading = nullptr;
	const FAttentionDirection* Focus = nullptr;
	double InsideGain = 1.0;
	double OutsideGain = 1.0;
	double OrientThreshold = 0.0;
	bool bIsNear = false;
	bool bCanNotice = false;
	FAttentionTimeUs ReflexDelayUs = 0;
	FAttentionTimeUs CognitiveDelayUs = 0;
};
}
