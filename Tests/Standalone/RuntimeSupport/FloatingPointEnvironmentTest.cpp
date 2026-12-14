#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "NexusRuntimeSupport/FloatingPointEnvironmentFailureScope.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <array>
#include <bit>
#include <barrier>
#include <cfenv>
#include <cstdio>
#include <cstring>
#include <thread>
#include <type_traits>

#if (defined(_WIN32) && defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__linux__) && defined(__x86_64__))
#define NEXUS_FP_TEST_X64 1
#include <xmmintrin.h>
#if defined(_WIN32)
#include <float.h>
#endif
#else
#define NEXUS_FP_TEST_X64 0
#endif

using namespace Nexus::RuntimeSupport;

namespace
{
static_assert(!std::is_copy_constructible_v<FScopedFloatingPointEnvironment>);
static_assert(!std::is_move_constructible_v<FScopedFloatingPointEnvironment>);
constexpr std::uint32_t Masks = 0x1f80;
constexpr std::uint32_t Flags = 0x003f;
constexpr std::uint32_t Daz = 0x0040;
constexpr std::uint32_t Rounding = 0x6000;
constexpr std::uint32_t Ftz = 0x8000;

[[nodiscard]] bool Require(bool Condition, const char* Message)
{
	if (!Condition)
	{
		std::fprintf(stderr, "%s\n", Message);
	}
	return Condition;
}

#if NEXUS_FP_TEST_X64
struct FObservedEnvironment
{
	std::uint32_t Mxcsr = 0;
	int Round = 0;
	int Exceptions = 0;
#if defined(_WIN32)
	unsigned int Control = 0;
#endif
	bool operator==(const FObservedEnvironment&) const = default;
};

[[nodiscard]] FObservedEnvironment Observe()
{
	FObservedEnvironment Result;
	Result.Mxcsr = _mm_getcsr();
	Result.Round = std::fegetround();
	Result.Exceptions = std::fetestexcept(FE_ALL_EXCEPT);
#if defined(_WIN32)
	_controlfp_s(&Result.Control, 0, 0);
#endif
	return Result;
}

class FRestoreCaller
{
public:
	FRestoreCaller()
	{
		Mxcsr = _mm_getcsr();
		std::fegetenv(&Environment);
	}
	~FRestoreCaller()
	{
		std::fesetenv(&Environment);
		_mm_setcsr(Mxcsr);
	}
private:
	std::fenv_t Environment{};
	std::uint32_t Mxcsr = 0;
};

[[nodiscard]] bool IsNormalized()
{
	const std::uint32_t Csr = _mm_getcsr();
	return (Csr & (Masks | Flags | Daz | Rounding | Ftz)) == Masks
		&& std::fegetround() == FE_TONEAREST && std::fetestexcept(FE_ALL_EXCEPT) == 0;
}

void SetAmbient(int Mode, std::uint32_t Extra, std::uint32_t Unmasked = 0)
{
	std::fesetenv(FE_DFL_ENV);
	std::fesetround(Mode);
	if ((Unmasked & 0x1000) == 0)
	{
		std::feraiseexcept(FE_INEXACT);
	}
	std::uint32_t Csr = _mm_getcsr() | Masks | Extra;
	if ((Unmasked & 0x0100) == 0)
	{
		Csr |= 0x0002;
	}
	_mm_setcsr(Csr & ~Unmasked);
}

#if defined(_MSC_VER)
#define NEXUS_FP_NOINLINE __declspec(noinline)
#else
#define NEXUS_FP_NOINLINE __attribute__((noinline))
#endif

NEXUS_FP_NOINLINE float Add(float A, float B) { return A + B; }
NEXUS_FP_NOINLINE float Multiply(float A, float B) { return A * B; }
NEXUS_FP_NOINLINE float Divide(float A, float B) { return A / B; }
NEXUS_FP_NOINLINE float MultiplySubtract(float A, float B, float C) { return A * B - C; }

[[nodiscard]] bool Numeric()
{
	FRestoreCaller Caller;
	const FObservedEnvironment Entry = Observe();
	SetAmbient(FE_DOWNWARD, Ftz | Daz);
	const FObservedEnvironment Ambient = Observe();
	FScopedFloatingPointEnvironment Scope;
	if (!Require(Scope.GetStatus() == EFloatingPointEnvironmentStatus::Ready, "numeric entry failed"))
	{
		return false;
	}
	const FObservedEnvironment Normalized = Observe();
	// Volatile integer loads prevent preparation-time folding of the operands.
	volatile std::uint32_t Raw[] = {0x00000001, 0x7e800000, 0x00800000, 0x3f000000,
		0x3f800000, 0x33800000, 0x3f800001, 0x3f7ffffe, 0x80000000, 0x7f7fffff, 0x40000000};
	std::array<float, 11> Value{};
	for (std::size_t Index = 0; Index < Value.size(); ++Index)
	{
		const std::uint32_t Bits = Raw[Index];
		Value[Index] = std::bit_cast<float>(Bits);
	}
	bool bResult = Require(std::bit_cast<std::uint32_t>(Multiply(Value[0], Value[1])) == 0x34000000,
		"subnormal input was not preserved");
	bResult &= Require(std::bit_cast<std::uint32_t>(Multiply(Value[2], Value[3])) == 0x00400000,
		"subnormal result was not preserved");
	bResult &= Require(std::bit_cast<std::uint32_t>(Divide(Value[0], Value[0])) == 0x3f800000,
		"subnormal divisor changed");
	bResult &= Require(std::bit_cast<std::uint32_t>(Add(Value[4], Value[5])) == 0x3f800000,
		"lower halfway case did not round even");
	bResult &= Require(std::bit_cast<std::uint32_t>(Add(Value[6], Value[5])) == 0x3f800002,
		"upper halfway case did not round even");
	bResult &= Require(std::bit_cast<std::uint32_t>(MultiplySubtract(Value[6], Value[7], Value[4])) == 0,
		"multiply subtract contracted");
	bResult &= Require(std::bit_cast<std::uint32_t>(Multiply(Value[8], Value[4])) == 0x80000000,
		"signed zero changed");
	bResult &= Require(std::bit_cast<std::uint32_t>(Multiply(Value[9], Value[10])) == 0x7f800000
		&& (std::fetestexcept(FE_OVERFLOW) & FE_OVERFLOW) != 0, "overflow was not masked and recorded");
	const auto Restored = Scope.Restore();
	bResult &= Require(Restored == EFloatingPointEnvironmentStatus::Ready && Observe() == Ambient,
		"numeric work leaked its exception flags");
	std::printf("entry MXCSR=%08x round=%d; altered=%08x; normalized=%08x round=%d\n",
		Entry.Mxcsr, Entry.Round, Ambient.Mxcsr, Normalized.Mxcsr, Normalized.Round);
	return bResult;
}

[[nodiscard]] bool EarlyReject()
{
	FScopedFloatingPointEnvironment Scope;
	return Scope.GetStatus() == EFloatingPointEnvironmentStatus::Ready && IsNormalized();
}

[[nodiscard]] bool Restoration()
{
	FRestoreCaller Caller;
	const std::array<int, 4> Modes{FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
	const std::array<std::uint32_t, 4> Denormals{0, Ftz, Daz, Ftz | Daz};
	for (int Mode : Modes)
	{
		for (std::uint32_t Denormal : Denormals)
		{
			for (std::uint32_t Unmasked : {0u, 0x0080u, 0x0100u, 0x0200u, 0x0400u, 0x0800u, 0x1000u, Masks})
			{
				SetAmbient(Mode, Denormal, Unmasked);
				const FObservedEnvironment Before = Observe();
				{
					FScopedFloatingPointEnvironment Scope;
					if (!Require(Scope.GetStatus() == EFloatingPointEnvironmentStatus::Ready && IsNormalized(),
						"ambient normalization failed"))
					{
						std::fprintf(stderr, "mode=%d denormal=%08x unmasked=%08x status=%u csr=%08x round=%d flags=%x\n",
							Mode, Denormal, Unmasked, static_cast<unsigned>(Scope.GetStatus()), _mm_getcsr(),
							std::fegetround(), std::fetestexcept(FE_ALL_EXCEPT));
						return false;
					}
					std::feraiseexcept(FE_INVALID | FE_DIVBYZERO | FE_UNDERFLOW);
				}
				if (!Require(Observe() == Before, "caller environment or sticky flags changed"))
				{
					return false;
				}
				if (!Require(EarlyReject() && Observe() == Before, "early return changed caller environment"))
				{
					return false;
				}
				FScopedFloatingPointEnvironment Explicit;
				const auto First = Explicit.Restore();
				const auto Second = Explicit.Restore();
				if (!Require(First == EFloatingPointEnvironmentStatus::Ready
					&& Second == EFloatingPointEnvironmentStatus::Ready && Observe() == Before,
					"explicit restoration was not idempotent"))
				{
					return false;
				}
			}
		}
	}
	return true;
}

[[nodiscard]] bool Faults()
{
	FRestoreCaller Caller;
	for (EFloatingPointEntryFailure Point : {EFloatingPointEntryFailure::AfterPreMask,
		EFloatingPointEntryFailure::AfterHoldExcept,
		EFloatingPointEntryFailure::AfterSetRounding, EFloatingPointEntryFailure::AfterSetMxcsr})
	{
		SetAmbient(FE_UPWARD, Ftz | Daz, 0x0400);
		const FObservedEnvironment Before = Observe();
		{
			FScopedFloatingPointEntryFailure Failure(Point);
			{
				FScopedFloatingPointEnvironment Scope;
				if (!Require(Scope.GetStatus() == EFloatingPointEnvironmentStatus::NormalizeFailed
					&& Observe() == Before, "partial entry did not restore caller environment"))
				{
					return false;
				}
				// An inactive failed scope must not overwrite later caller changes on destruction.
				std::fesetround(FE_DOWNWARD);
			}
			if (!Require(std::fegetround() == FE_DOWNWARD, "failed entry destructor restored twice"))
			{
				return false;
			}
			{
				FScopedFloatingPointEntryFailure NoFailure(EFloatingPointEntryFailure::None);
				if (!Require(EarlyReject(), "nested fault override failed"))
				{
					return false;
				}
			}
			FScopedFloatingPointEnvironment Again;
			if (!Require(Again.GetStatus() == EFloatingPointEnvironmentStatus::NormalizeFailed,
				"nested fault scope did not restore injection"))
			{
				return false;
			}
		}
		if (!Require(EarlyReject(), "fault injection escaped its scope"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool Nesting()
{
	FRestoreCaller Caller;
	SetAmbient(FE_TOWARDZERO, Daz);
	const FObservedEnvironment Before = Observe();
	{
		FScopedFloatingPointEnvironment Outer;
		std::feraiseexcept(FE_INEXACT);
		const FObservedEnvironment OuterState = Observe();
		{
			FScopedFloatingPointEnvironment Inner;
			if (!Require(Inner.GetStatus() == EFloatingPointEnvironmentStatus::Ready && IsNormalized(),
				"nested entry failed"))
			{
				return false;
			}
			std::feraiseexcept(FE_OVERFLOW);
		}
		if (!Require(Observe() == OuterState, "inner scope changed outer flags"))
		{
			return false;
		}
	}
	return Require(Observe() == Before, "outer scope did not restore caller");
}

[[nodiscard]] bool Threads()
{
	FRestoreCaller Caller;
	SetAmbient(FE_UPWARD, Ftz);
	const FObservedEnvironment Before = Observe();
	bool bFirst = false;
	bool bSecond = false;
	std::barrier Sync(2);
	std::thread First([&bFirst, &Sync]()
	{
		FRestoreCaller ThreadCaller;
		SetAmbient(FE_DOWNWARD, Daz);
		const FObservedEnvironment ThreadBefore = Observe();
		{
			FScopedFloatingPointEntryFailure Failure(EFloatingPointEntryFailure::AfterSetMxcsr);
			Sync.arrive_and_wait();
			FScopedFloatingPointEnvironment Scope;
			bFirst = Scope.GetStatus() == EFloatingPointEnvironmentStatus::NormalizeFailed
				&& Observe() == ThreadBefore;
			Sync.arrive_and_wait();
		}
	});
	std::thread Second([&bSecond, &Sync]()
	{
		FRestoreCaller ThreadCaller;
		SetAmbient(FE_TOWARDZERO, Ftz | Daz);
		const FObservedEnvironment ThreadBefore = Observe();
		Sync.arrive_and_wait();
		bSecond = EarlyReject() && Observe() == ThreadBefore;
		Sync.arrive_and_wait();
	});
	First.join();
	Second.join();
	return Require(bFirst && bSecond && Observe() == Before, "thread environment or fault state leaked");
}

[[nodiscard]] bool Allocations()
{
	FRestoreCaller Caller;
	if (!Require(Nexus::AITransport::Tests::AllocationProbe::Calibrate(), "allocation probe calibration failed")
		|| !EarlyReject())
	{
		return false;
	}
	const std::size_t Before = FFallibleAllocation::AllocationAttempts();
	Nexus::AITransport::Tests::AllocationProbe::Begin();
	bool bReady = true;
	for (std::size_t Index = 0; Index < 128; ++Index)
	{
		FScopedFloatingPointEnvironment Scope;
		bReady &= Scope.GetStatus() == EFloatingPointEnvironmentStatus::Ready;
		{
			FScopedFloatingPointEntryFailure Failure(EFloatingPointEntryFailure::AfterSetMxcsr);
			FScopedFloatingPointEnvironment Failed;
			bReady &= Failed.GetStatus() == EFloatingPointEnvironmentStatus::NormalizeFailed;
		}
	}
	const std::size_t OrdinaryAndAligned = Nexus::AITransport::Tests::AllocationProbe::End();
	return Require(bReady && OrdinaryAndAligned == 0 && FFallibleAllocation::AllocationAttempts() == Before,
		"FP scope entry, rollback or restoration allocated");
}
#endif
}

int main(int Argc, char** Argv)
{
#if NEXUS_FP_TEST_X64
	if (Argc != 2)
	{
		return 2;
	}
	struct FCase { const char* Name; bool (*Run)(); };
	const FCase Cases[] = {{"numeric", Numeric}, {"restore", Restoration}, {"fault", Faults},
		{"nesting", Nesting}, {"threads", Threads}, {"allocations", Allocations}};
	for (const FCase& Candidate : Cases)
	{
		if (std::strcmp(Argv[1], Candidate.Name) == 0)
		{
			return Candidate.Run() ? 0 : 1;
		}
	}
	return 2;
#else
	static_cast<void>(Argc);
	static_cast<void>(Argv);
	FScopedFloatingPointEnvironment Scope;
	return Require(Scope.GetStatus() == EFloatingPointEnvironmentStatus::Unsupported,
		"unsupported architecture changed contract") ? 0 : 1;
#endif
}
