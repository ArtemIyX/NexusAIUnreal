#pragma once

#include "Blackboard/Data/Enums/BlackboardKind.h"
#include "Blackboard/Data/Structs/BlackboardKeyDefinition.h"
#include "Blackboard/Data/Structs/BlackboardLayoutLimits.h"

#include <span>

namespace Nexus::Blackboard
{
struct FBlackboardLayoutDefinition
{
	EBlackboardKind Kind = EBlackboardKind::Agent;
	std::span<const FBlackboardKeyDefinition> Keys{};
	FBlackboardLayoutLimits Limits{};
};
}
