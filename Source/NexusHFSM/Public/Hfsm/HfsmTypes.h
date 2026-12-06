#pragma once

#include <cstdint>

#ifndef NEXUSHFSM_API
#define NEXUSHFSM_API
#endif

using FHfsmId = std::uint32_t;
using FHfsmStateId = FHfsmId;
using FHfsmTaskId = FHfsmId;
using FHfsmBindingId = FHfsmId;
using FHfsmGuardId = FHfsmId;
using FHfsmTransitionId = FHfsmId;
using FHfsmEventMask = std::uint64_t;
using FHfsmPriority = std::int32_t;
