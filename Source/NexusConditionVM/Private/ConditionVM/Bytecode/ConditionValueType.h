#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionValueType : std::uint8_t
{
	None,
	Bool,
	Int32,
	Float32,
};
}
