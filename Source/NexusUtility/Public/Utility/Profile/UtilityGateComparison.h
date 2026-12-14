#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityGateComparison : std::uint8_t
{
	Equal,
	NotEqual,
	Less,
	LessEqual,
	Greater,
	GreaterEqual,
};
}
