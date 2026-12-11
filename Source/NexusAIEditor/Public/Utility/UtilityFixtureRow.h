#pragma once

#include "Utility/UtilityRuntimeRow.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"

namespace Nexus::Utility
{
struct FUtilityFixtureRow
{
	FUtilityRuntimeRow Input;
	FUtilityCandidateDiagnostic Evaluation;
	FUtilityBucketRank Rank = 0;
};
}
