#pragma once

#include "Utility/Data/Structs/UtilityCommitment.h"

#include <optional>
#include <span>

namespace Nexus::Utility
{
struct FUtilityCandidateDiagnostic;
struct FUtilityCandidateState;

struct FUtilityPreparedInput
{
	// One state per original candidate and one value per original consideration, both in preparation order.
	std::span<const FUtilityCandidateState> Candidates;
	std::span<const FUtilityValue> Values;
	std::optional<FUtilityCommitment> Commitment;
	// Use independent storage per request and disjoint from all inputs and batch results.
	std::span<FUtilityCandidateDiagnostic> Diagnostics;
};
}
