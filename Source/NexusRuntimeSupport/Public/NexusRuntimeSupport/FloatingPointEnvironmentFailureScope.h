#pragma once

#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"

namespace Nexus::RuntimeSupport
{
enum class EFloatingPointEntryFailure : std::uint8_t
{
	None,
	AfterPreMask,
	AfterHoldExcept,
	AfterSetRounding,
	AfterSetMxcsr
};

// Entry faults exercise rollback independently of allocation-attempt instrumentation.
class FScopedFloatingPointEntryFailure final
{
public:
	NEXUSRUNTIMESUPPORT_API explicit FScopedFloatingPointEntryFailure(EFloatingPointEntryFailure Failure) noexcept;
	NEXUSRUNTIMESUPPORT_API ~FScopedFloatingPointEntryFailure() noexcept;

	FScopedFloatingPointEntryFailure(const FScopedFloatingPointEntryFailure&) = delete;
	FScopedFloatingPointEntryFailure& operator=(const FScopedFloatingPointEntryFailure&) = delete;
	FScopedFloatingPointEntryFailure(FScopedFloatingPointEntryFailure&&) = delete;
	FScopedFloatingPointEntryFailure& operator=(FScopedFloatingPointEntryFailure&&) = delete;

private:
	EFloatingPointEntryFailure Previous = EFloatingPointEntryFailure::None;
};
}
