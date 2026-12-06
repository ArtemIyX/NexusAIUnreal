#pragma once

#include <cstdint>

namespace Nexus::HTN
{
enum class EHtnTaskKind : std::uint8_t
{
	Primitive,
	Compound
};
}
