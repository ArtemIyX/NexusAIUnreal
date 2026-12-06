#pragma once

#include "Blackboard/Data/Enums/BlackboardValueType.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <string>

namespace Nexus::Blackboard
{
struct FBlackboardKeyMetadata
{
	std::string Name;
	EBlackboardValueType Type;
	FBlackboardDefaultValue DefaultValue;
	FBlackboardWriterId Writer;
	FBlackboardKeyId Id;
	FBlackboardOffset Offset;
	FBlackboardSize Size;
};
}
