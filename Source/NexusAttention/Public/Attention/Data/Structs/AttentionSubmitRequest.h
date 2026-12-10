#pragma once

#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionDiagnostic.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <span>

namespace Nexus::Attention
{
struct FAttentionSubmitRequest
{
	const FAttentionSnapshot& Snapshot;
	std::span<const FAttentionCue> Cues;
	// Optional output in canonical cue-key order. An empty span disables diagnostics.
	std::span<FAttentionDiagnostic> Diagnostics{};
};
}
