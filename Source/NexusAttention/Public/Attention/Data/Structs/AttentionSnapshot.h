#pragma once

#include "Attention/Data/Enums/AttentionTier.h"
#include "Attention/Data/Structs/AttentionBinding.h"
#include "Attention/Data/Structs/AttentionDirection.h"

#include <optional>

namespace Nexus::Attention
{
struct FAttentionSnapshot
{
	FAttentionBinding Binding;
	FAttentionTimeUs SampleUs = 0;
	EAttentionTier Tier = EAttentionTier::Near;
	double Arousal = 0.0;
	double FocusStrength = 0.0;
	double CognitiveLoad = 0.0;
	// Normalized interpolation weights between the profile's minimum and maximum delays.
	double ReflexDelayFactor = 1.0 / 3.0;
	double CognitiveDelayFactor = 3.0 / 14.0;
	std::optional<FAttentionDirection> FocusDirection;
	std::optional<FAttentionDirection> Heading;
};
}
