#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionResultKind : std::uint8_t
{
	Bool,
	Float32,
};
}
