#pragma once

#include <cstdint>

namespace Nexus::Blackboard
{
enum class EBlackboardKind : std::uint8_t
{
	Agent = 0,
	Squad = 1,
};
}
