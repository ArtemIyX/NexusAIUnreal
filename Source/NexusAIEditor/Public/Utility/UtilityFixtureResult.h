#pragma once

#include "Utility/UtilityFixtureOutcome.h"
#include "Utility/UtilityFixtureRow.h"
#include "Utility/Profile/UtilityProfileError.h"
#include "Utility/UtilityRuntimeResult.h"
#include "Containers/Array.h"

namespace Nexus::Utility
{
struct FUtilityFixtureResult
{
	int32 FixtureId = 0;
	std::uint32_t ProfileId = 0;
	EUtilityFixtureOutcome Outcome = EUtilityFixtureOutcome::Passed;
	FUtilityProfileError Error;
	FUtilityRuntimeResult Decision;
	FUtilityCandidateKey Leading;
	FUtilityCandidateKey Following;
	std::optional<double> SmallestMargin;
	TArray<FUtilityFixtureRow> Rows;
	TArray<int32> RankOrder;
};
}
