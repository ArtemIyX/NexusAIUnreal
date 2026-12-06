#pragma once

#include <cstdint>
#include <limits>

namespace Nexus::HTN
{
using FHtnFactMask = std::uint64_t;
using FHtnIndex = std::uint32_t;
using FHtnTaskId = FHtnIndex;
using FHtnMethodId = FHtnIndex;
using FHtnOperatorId = FHtnIndex;
using FHtnPayloadId = FHtnIndex;
using FHtnDepth = std::uint32_t;
using FHtnPriority = std::int32_t;
using FHtnOperationCount = std::uint32_t;

inline constexpr FHtnIndex InvalidHtnIndex = std::numeric_limits<FHtnIndex>::max();
inline constexpr FHtnDepth HtnHardMaxDepth = 16;
inline constexpr FHtnOperationCount HtnDefaultMaxOperations = 256;
}
