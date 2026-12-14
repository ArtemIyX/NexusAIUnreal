#pragma once

#include "Utility/UtilityRejection.h"
#include "Utility/UtilityTargetKey.h"
#include "Utility/Data/Structs/UtilityCandidateKey.h"

namespace Nexus::Utility
{
struct FUtilityRuntimeRow
{
	FUtilityCandidateKey Key;
	FUtilityTargetKey Target;
	EUtilityRejection Rejection = EUtilityRejection::None;
};
}
