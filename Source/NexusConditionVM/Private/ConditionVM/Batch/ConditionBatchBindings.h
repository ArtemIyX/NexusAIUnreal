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
	const std::byte* SharedSquad = nullptr;
	const std::uint32_t* ColumnWords = nullptr;
	std::size_t ColumnStride = 0;
	FConditionBatchPacket::FMask FailedLanes = 0;
};
}
#endif
