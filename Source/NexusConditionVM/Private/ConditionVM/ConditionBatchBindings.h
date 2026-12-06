#pragma once

#include "ConditionBatchPacket.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
namespace Nexus::ConditionVM
{
struct FConditionBatchBindings
{
	using FBases = std::array<const std::byte*, FConditionBatchPacket::LaneCount>;

	FConditionBatchPacket::FContexts Contexts;
	FBases Agent{};
	FBases Squad{};
};
}
#endif
