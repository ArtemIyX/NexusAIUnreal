#pragma once

#include "Attention/Data/Structs/AttentionCueKey.h"
#include "Attention/Data/Structs/AttentionScore.h"

namespace Nexus::Attention
{
struct FAttentionDiagnostic
{
	FAttentionCueKey Key;
	FAttentionScore Score;

	[[nodiscard]] bool operator==(const FAttentionDiagnostic&) const noexcept = default;
};
}
