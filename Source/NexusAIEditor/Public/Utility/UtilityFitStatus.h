#pragma once

#include "CoreTypes.h"

namespace Nexus::Utility
{
enum class EUtilityFitStatus : uint8
{
	Invalid,
	StructuralConflict,
	Infeasible,
	Capped,
	VerifiedProposal,
};
}
