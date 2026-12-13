#pragma once

#if defined(NEXUS_RUNTIME_SUPPORT_UNREAL) && NEXUS_RUNTIME_SUPPORT_UNREAL
#include "HAL/Platform.h"
#elif !defined(NEXUSRUNTIMESUPPORT_API)
#define NEXUSRUNTIMESUPPORT_API
#endif

#include <cfenv>
#include <cstdint>

namespace Nexus::RuntimeSupport
{
enum class EFloatingPointEnvironmentStatus : std::uint8_t
{
	Ready,
	Unsupported,
	CaptureFailed,
	NormalizeFailed,
	RestoreFailed
};

// Normalizes the current thread only. Direct domain callers retain their documented FP preconditions.
class FScopedFloatingPointEnvironment final
{
public:
	NEXUSRUNTIMESUPPORT_API FScopedFloatingPointEnvironment() noexcept;
	NEXUSRUNTIMESUPPORT_API ~FScopedFloatingPointEnvironment() noexcept;

	[[nodiscard]] NEXUSRUNTIMESUPPORT_API EFloatingPointEnvironmentStatus GetStatus() const noexcept;
	// RestoreFailed retains captured state for a destructor retry; executed work cannot be rolled back.
	[[nodiscard]] NEXUSRUNTIMESUPPORT_API EFloatingPointEnvironmentStatus Restore() noexcept;

	FScopedFloatingPointEnvironment(const FScopedFloatingPointEnvironment&) = delete;
	FScopedFloatingPointEnvironment& operator=(const FScopedFloatingPointEnvironment&) = delete;
	FScopedFloatingPointEnvironment(FScopedFloatingPointEnvironment&&) = delete;
	FScopedFloatingPointEnvironment& operator=(FScopedFloatingPointEnvironment&&) = delete;

private:
	std::fenv_t SavedEnvironment{};
	std::uint32_t SavedMxcsr = 0;
	EFloatingPointEnvironmentStatus Status = EFloatingPointEnvironmentStatus::Unsupported;
	bool bActive = false;
};
}
