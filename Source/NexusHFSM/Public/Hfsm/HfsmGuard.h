#pragma once

#include "Hfsm/Data/Structs/HfsmGuardArgs.h"

namespace Nexus::HFSM
{
// Guards observe the pre-transition host and event snapshot and must be deterministic and side-effect-free.
using FHfsmGuard = bool (*)(const void*, const FHfsmGuardArgs&) noexcept;
}
