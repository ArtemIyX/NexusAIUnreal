#pragma once

#include <cstdint>

#ifndef NEXUSHFSM_API
#define NEXUSHFSM_API
#endif

namespace Nexus::HFSM
{
using FHfsmId = std::uint32_t;
using FHfsmStateId = FHfsmId;
using FHfsmTaskId = FHfsmId;
using FHfsmBindingId = FHfsmId;
using FHfsmGuardId = FHfsmId;
using FHfsmTransitionId = FHfsmId;
using FHfsmEventMask = std::uint64_t;
using FHfsmReadyMask = std::uint64_t;
using FHfsmPriority = std::int32_t;
}
