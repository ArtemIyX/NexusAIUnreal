#pragma once

#include "Blackboard/BlackboardBoard.h"

#include <cstddef>

namespace Nexus::Blackboard::Tests
{
struct FBlackboardBenchmarkSlot
{
	FBlackboardBoard Writer;
	FBlackboardView Reader;
	std::byte* Direct = nullptr;
};
}
