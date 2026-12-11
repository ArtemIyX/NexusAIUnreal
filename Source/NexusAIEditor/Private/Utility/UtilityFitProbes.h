#pragma once

#include "Utility/UtilityRuntimeProfile.h"

namespace Nexus::Utility
{
struct FUtilityFitProbes
{
	FUtilityRuntimeProfileLease Unit;
	FUtilityRuntimeProfileLease Minimum;
	FUtilityRuntimeProfileLease Maximum;
};
}
