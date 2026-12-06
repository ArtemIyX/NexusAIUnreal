#pragma once

#include <cstdint>

namespace Nexus::Blackboard
{
enum class EBlackboardValueType : std::uint8_t
{
	Bool = 0,
	Int32 = 1,
	Float32 = 2,
};
}
