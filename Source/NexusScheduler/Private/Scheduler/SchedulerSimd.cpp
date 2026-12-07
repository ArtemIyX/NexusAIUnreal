#include "SchedulerSimd.h"
#include "Scheduler/Scheduler.h"

#if NEXUSSCHEDULER_X64_SIMD
#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

namespace Nexus::Scheduler
{
bool FScheduler::IsBackendAvailable(const ESchedulerBackend Candidate) noexcept
{
	if (Candidate == ESchedulerBackend::ScalarFast || Candidate == ESchedulerBackend::Auto)
	{
		return true;
	}
#if NEXUSSCHEDULER_X64_SIMD
	if (Candidate != ESchedulerBackend::AVX2 && Candidate != ESchedulerBackend::AVX512)
	{
		return false;
	}
	constexpr unsigned FeatureLeaf = 1;
	constexpr unsigned ExtendedLeaf = 7;
	constexpr unsigned OsxsaveAndAvx = (1U << 27U) | (1U << 28U);
	constexpr unsigned Avx2 = 1U << 5U;
	constexpr unsigned Avx512F = 1U << 16U;
	constexpr unsigned YmmState = 0x6;
	constexpr unsigned ZmmState = 0xE6;
	unsigned Features = 0;
	std::uint64_t Xstate = 0;
#if defined(_MSC_VER)
	int Registers[4]{};
	__cpuid(Registers, 0);
	if (Registers[0] < static_cast<int>(ExtendedLeaf))
	{
		return false;
	}
	__cpuid(Registers, FeatureLeaf);
	if ((static_cast<unsigned>(Registers[2]) & OsxsaveAndAvx) != OsxsaveAndAvx)
	{
		return false;
	}
	Xstate = _xgetbv(0);
	__cpuidex(Registers, ExtendedLeaf, 0);
	Features = static_cast<unsigned>(Registers[1]);
#else
	unsigned Eax = 0;
	unsigned Ebx = 0;
	unsigned Ecx = 0;
	unsigned Edx = 0;
	if (__get_cpuid_max(0, nullptr) < ExtendedLeaf)
	{
		return false;
	}
	__cpuid_count(FeatureLeaf, 0, Eax, Ebx, Ecx, Edx);
	if ((Ecx & OsxsaveAndAvx) != OsxsaveAndAvx)
	{
		return false;
	}
	unsigned Low = 0;
	unsigned High = 0;
	__asm__ volatile("xgetbv" : "=a"(Low), "=d"(High) : "c"(0));
	Xstate = (static_cast<std::uint64_t>(High) << 32U) | Low;
	__cpuid_count(ExtendedLeaf, 0, Eax, Ebx, Ecx, Edx);
	Features = Ebx;
#endif
	if (Candidate == ESchedulerBackend::AVX2)
	{
		return (Features & Avx2) != 0 && (Xstate & YmmState) == YmmState;
	}
	return (Features & Avx512F) != 0 && (Xstate & ZmmState) == ZmmState;
#else
	return false;
#endif
}

FSchedulerCount FSchedulerSimd::LaneCount(const ESchedulerBackend Backend) noexcept
{
#if NEXUSSCHEDULER_X64_SIMD
	constexpr FSchedulerCount Avx2Lanes = 4;
	constexpr FSchedulerCount Avx512Lanes = 8;
	if (Backend == ESchedulerBackend::AVX2)
	{
		return Avx2Lanes;
	}
	if (Backend == ESchedulerBackend::AVX512)
	{
		return Avx512Lanes;
	}
#else
	static_cast<void>(Backend);
#endif
	return 0;
}

FSchedulerSimd::FInvalidMask FSchedulerSimd::SelectValidation(const ESchedulerBackend Backend) noexcept
{
#if NEXUSSCHEDULER_X64_SIMD
	if (Backend == ESchedulerBackend::AVX2)
	{
		return FSchedulerSimd::ValidateAvx2;
	}
	if (Backend == ESchedulerBackend::AVX512)
	{
		return FSchedulerSimd::ValidateAvx512;
	}
#else
	static_cast<void>(Backend);
#endif
	return nullptr;
}

FSchedulerSimd::FEligibilityMasks FSchedulerSimd::SelectEligibility(const ESchedulerBackend Backend) noexcept
{
#if NEXUSSCHEDULER_X64_SIMD
	if (Backend == ESchedulerBackend::AVX2)
	{
		return FSchedulerSimd::EligibleAvx2;
	}
	if (Backend == ESchedulerBackend::AVX512)
	{
		return FSchedulerSimd::EligibleAvx512;
	}
#else
	static_cast<void>(Backend);
#endif
	return nullptr;
}

FSchedulerSimd::FLessMask FSchedulerSimd::SelectLess(const ESchedulerBackend Backend) noexcept
{
#if NEXUSSCHEDULER_X64_SIMD
	if (Backend == ESchedulerBackend::AVX2)
	{
		return FSchedulerSimd::LessAvx2;
	}
	if (Backend == ESchedulerBackend::AVX512)
	{
		return FSchedulerSimd::LessAvx512;
	}
#else
	static_cast<void>(Backend);
#endif
	return nullptr;
}
}
