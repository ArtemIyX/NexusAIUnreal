#pragma once

#if defined(NEXUS_RUNTIME_SUPPORT_UNREAL) && NEXUS_RUNTIME_SUPPORT_UNREAL
#include "Misc/AssertionMacros.h"

#define NEXUS_CHECKS_ENABLED DO_CHECK
#if DO_CHECK
#define NEXUS_CHECKF(Condition, Message, ...) checkf(Condition, TEXT(Message) __VA_OPT__(, ) __VA_ARGS__)
#else
#define NEXUS_CHECKF(Condition, Message, ...) ((void)0)
#endif
#define NEXUS_ENSURE_MSGF(Condition, Message, ...) ensureMsgf(Condition, TEXT(Message) __VA_OPT__(, ) __VA_ARGS__)
#else
#include <cassert>

#if defined(NDEBUG)
#define NEXUS_CHECKS_ENABLED 0
#else
#define NEXUS_CHECKS_ENABLED 1
#endif

#define NEXUS_CHECKF(Condition, Message, ...) assert((Condition) && (Message))
#define NEXUS_ENSURE_MSGF(Condition, Message, ...) ((Condition) ? true : (assert(false && (Message)), false))
#endif
