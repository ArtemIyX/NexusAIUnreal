#pragma once

#include "Blackboard/BlackboardAbi.h"
#include "Blackboard/Data/Enums/BlackboardValueType.h"

#include <string_view>

namespace Nexus::Blackboard
{
struct FBlackboardKeyDefinition
{
	std::string_view Name;
	EBlackboardValueType Type = EBlackboardValueType::Bool;
	FBlackboardDefaultValue DefaultValue = false;
	FBlackboardWriterId Writer = FBlackboardAbi::InvalidWriter;
};
}
