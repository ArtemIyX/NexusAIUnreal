#pragma once

#include "Blackboard/BlackboardAbi.h"
#include "Blackboard/Data/Enums/BlackboardLayoutError.h"

#include <cstddef>

namespace Nexus::Blackboard
{
struct FBlackboardLayoutDiagnostic
{
	EBlackboardLayoutError Error = EBlackboardLayoutError::None;
	// When present, indexes the authored declarations, before sorting.
	FBlackboardKeyId KeyIndex = FBlackboardAbi::InvalidKey;
	std::size_t Limit = 0;
};
}
