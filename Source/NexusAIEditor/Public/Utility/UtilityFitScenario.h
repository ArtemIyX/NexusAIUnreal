#pragma once

#include "Utility/UtilityFixtureOutcome.h"
#include "Utility/UtilityFitReason.h"
#include "Utility/UtilityRejection.h"
#include "Utility/Data/Structs/UtilityCandidateKey.h"
#include <optional>

namespace Nexus::Utility
{
struct FUtilityFitScenario
{
	int32 SetId = 0;
	int32 FixtureId = 0;
	EUtilityFixtureOutcome Outcome = EUtilityFixtureOutcome::InvalidFixture;
	EUtilityFitReason Reason = EUtilityFitReason::None;
	EUtilityRejection Rejection = EUtilityRejection::None;
	FUtilityCandidateKey Leading;
	FUtilityCandidateKey Following;
	std::optional<double> SmallestMargin;
	bool bIsInConflictingSubset = false;
};
}
