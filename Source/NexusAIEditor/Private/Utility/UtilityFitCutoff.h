#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityFitCutoff
{
	FUtilityValue FirstQualified = 0.0F;
	FUtilityValue LastSuppressed = 0.0F;
	bool bCanQualify = false;
	bool bCanSuppress = false;
	bool bIsAlwaysSuppressed = false;
	FUtilityScore FixedQualifiedScore = 0.0;
};
}
