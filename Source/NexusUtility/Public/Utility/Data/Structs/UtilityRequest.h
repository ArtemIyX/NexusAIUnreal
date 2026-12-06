#pragma once

#include "Utility/Data/Structs/UtilityCommitment.h"

#include <optional>
#include <span>

namespace Nexus::Utility
{
struct FUtilityBucket;
struct FUtilityCandidate;
struct FUtilityCandidateDiagnostic;

struct FUtilityRequest
{
	// All views and nested views must stay valid for the duration of Evaluate.
	std::span<const FUtilityBucket> Buckets;       // Strictly descending by rank.
	std::span<const FUtilityCandidate> Candidates; // Strictly ascending by key.
	std::optional<FUtilityCommitment> Commitment;

	// Empty disables reporting. Otherwise, supply one output per candidate, independent of input storage.
	std::span<FUtilityCandidateDiagnostic> Diagnostics;
};
}
