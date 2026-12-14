#pragma once

#include "Attention/Data/Structs/AttentionBinding.h"
#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Attention/Data/Structs/AttentionReflex.h"

#include <span>

namespace Nexus::Attention
{
struct FAttentionReleaseRequest
{
	FAttentionBinding Binding;
	FAttentionTimeUs NowUs = 0;
	bool bIsReflexService = false;
	bool bIsCognitiveService = false;
	std::span<FAttentionReflex> Reflex{};
	std::span<FAttentionCognitive> Cognitive{};
};
}
