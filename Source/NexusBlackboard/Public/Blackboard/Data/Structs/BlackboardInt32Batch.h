#pragma once

#include "Blackboard/BlackboardKey.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Blackboard
{
struct FBlackboardInt32Batch
{
	const TBlackboardKey<std::int32_t>& Key;
	std::span<const std::byte> Pool;
	std::span<std::int32_t> Output;
};
}
