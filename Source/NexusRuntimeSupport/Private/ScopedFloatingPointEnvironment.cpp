#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "NexusRuntimeSupport/FloatingPointEnvironmentFailureScope.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#if (defined(_WIN32) && defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__linux__) && defined(__x86_64__))
#define NEXUS_FP_ENVIRONMENT_X64 1
#include <xmmintrin.h>
#else
#define NEXUS_FP_ENVIRONMENT_X64 0
#endif

namespace Nexus::RuntimeSupport
{
namespace
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
thread_local EFloatingPointEntryFailure EntryFailure = EFloatingPointEntryFailure::None;
#endif

#if NEXUS_FP_ENVIRONMENT_X64
constexpr std::uint32_t ExceptionMasks = 0x1f80;
constexpr std::uint32_t ExceptionFlags = 0x003f;
constexpr std::uint32_t DenormalsAreZero = 0x0040;
constexpr std::uint32_t RoundingControl = 0x6000;
constexpr std::uint32_t FlushToZero = 0x8000;
constexpr std::uint32_t ClearedControls = ExceptionFlags | DenormalsAreZero | RoundingControl | FlushToZero;

[[nodiscard]] bool FailAt(EFloatingPointEntryFailure Point) noexcept
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	return EntryFailure == Point;
#else
	static_cast<void>(Point);
	return false;
#endif
}
#endif
}

FScopedFloatingPointEntryFailure::FScopedFloatingPointEntryFailure(EFloatingPointEntryFailure Failure) noexcept
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	Previous = EntryFailure;
	EntryFailure = Failure;
#else
	static_cast<void>(Failure);
#endif
}

FScopedFloatingPointEntryFailure::~FScopedFloatingPointEntryFailure() noexcept
{
#if !defined(UE_BUILD_SHIPPING) || !UE_BUILD_SHIPPING
	EntryFailure = Previous;
#endif
}

FScopedFloatingPointEnvironment::FScopedFloatingPointEnvironment() noexcept
{
#if NEXUS_FP_ENVIRONMENT_X64
	SavedMxcsr = _mm_getcsr();
	if (std::fegetenv(&SavedEnvironment) != 0)
	{
		Status = EFloatingPointEnvironmentStatus::CaptureFailed;
		return;
	}
	bActive = true;
	// Standard fenv normalization requires non-stop SSE controls even when caller masks differ.
	_mm_setcsr(SavedMxcsr | ExceptionMasks);
	bool bReady = !FailAt(EFloatingPointEntryFailure::AfterPreMask);
	std::fenv_t Temporary{};
	if (bReady)
	{
		bReady = std::feholdexcept(&Temporary) == 0;
	}
	if (bReady)
	{
		bReady = !FailAt(EFloatingPointEntryFailure::AfterHoldExcept);
	}
	if (bReady)
	{
		bReady = std::fesetround(FE_TONEAREST) == 0;
	}
	if (bReady)
	{
		bReady = !FailAt(EFloatingPointEntryFailure::AfterSetRounding);
	}
	if (bReady)
	{
		const std::uint32_t NormalizedMxcsr = (SavedMxcsr | ExceptionMasks) & ~ClearedControls;
		_mm_setcsr(NormalizedMxcsr);
		bReady = !FailAt(EFloatingPointEntryFailure::AfterSetMxcsr)
			&& std::fegetround() == FE_TONEAREST && _mm_getcsr() == NormalizedMxcsr;
	}
	if (bReady)
	{
		Status = EFloatingPointEnvironmentStatus::Ready;
		return;
	}
	const EFloatingPointEnvironmentStatus Restored = Restore();
	Status = Restored == EFloatingPointEnvironmentStatus::Ready
		? EFloatingPointEnvironmentStatus::NormalizeFailed : EFloatingPointEnvironmentStatus::RestoreFailed;
#endif
}

FScopedFloatingPointEnvironment::~FScopedFloatingPointEnvironment() noexcept
{
	EFloatingPointEnvironmentStatus Restored = Restore();
	if (Restored == EFloatingPointEnvironmentStatus::RestoreFailed)
	{
		Restored = Restore();
		static_cast<void>(NEXUS_ENSURE_MSGF(Restored == EFloatingPointEnvironmentStatus::Ready,
			"Cannot restore captured floating-point environment"));
	}
}

EFloatingPointEnvironmentStatus FScopedFloatingPointEnvironment::GetStatus() const noexcept
{
	return Status;
}

EFloatingPointEnvironmentStatus FScopedFloatingPointEnvironment::Restore() noexcept
{
	if (!bActive)
	{
		return EFloatingPointEnvironmentStatus::Ready;
	}
#if NEXUS_FP_ENVIRONMENT_X64
	const int Result = std::fesetenv(&SavedEnvironment);
	_mm_setcsr(SavedMxcsr);
	if (Result != 0)
	{
		Status = EFloatingPointEnvironmentStatus::RestoreFailed;
		return Status;
	}
	bActive = false;
#endif
	return EFloatingPointEnvironmentStatus::Ready;
}
}
