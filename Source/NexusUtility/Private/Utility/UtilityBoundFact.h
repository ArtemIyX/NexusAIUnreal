#pragma once

#include "Blackboard/BlackboardKey.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <variant>

namespace Nexus::Utility
{
struct FUtilityBoundFact
{
	using FValueKey = std::variant<Blackboard::TBlackboardKey<bool>, Blackboard::TBlackboardKey<std::int32_t>,
		Blackboard::TBlackboardKey<float>>;

	FValueKey Value;
	Blackboard::TBlackboardKey<bool> Available;
	Blackboard::FBlackboardOffset ValueOffset = 0;
	Blackboard::FBlackboardOffset AvailableOffset = 0;
};
}
