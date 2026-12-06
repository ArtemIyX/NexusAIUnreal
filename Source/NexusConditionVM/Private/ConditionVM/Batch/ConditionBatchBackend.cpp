#include "ConditionBatchBackend.h"

#include "ConditionBatchPlatform.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"

#if NEXUSCONDITIONVM_HAS_AVX2 && defined(_MSC_VER)
#include <intrin.h>
#endif

namespace Nexus::ConditionVM
{
bool FConditionBatchBackend::CanUseAvx2() noexcept
{
#if NEXUSCONDITIONVM_HAS_AVX2
	static const bool bHasAvx2 = DetectAvx2();
	return bHasAvx2;
#else
	return false;
#endif
}

#if !NEXUSCONDITIONVM_HAS_AVX2
FConditionBatchPacket::FMask FConditionBatchBackend::Evaluate(std::span<const FConditionInstruction>,
	FConditionBatchPacket::FInputs, FConditionBatchPacket::FWords&, bool) noexcept
{
	return FConditionBatchPacket::AllLanes;
}
#endif

#if NEXUSCONDITIONVM_HAS_AVX2
bool FConditionBatchBackend::DetectAvx2() noexcept
{
#if defined(_MSC_VER)
	constexpr int MaxLeaf = 0;
	constexpr int FeatureLeaf = 1;
	constexpr int ExtendedFeatureLeaf = 7;
	constexpr std::size_t Eax = 0;
	constexpr std::size_t Ebx = 1;
	constexpr std::size_t Ecx = 2;
	constexpr int OsXSaveAndAvx = (1 << 27) | (1 << 28);
	constexpr unsigned XmmYmmState = (1U << 1) | (1U << 2);
	constexpr int Avx2 = 1 << 5;
	int Registers[4]{};
	__cpuid(Registers, MaxLeaf);
	if (Registers[Eax] < ExtendedFeatureLeaf)
	{
		return false;
	}
	__cpuid(Registers, FeatureLeaf);
	if ((Registers[Ecx] & OsXSaveAndAvx) != OsXSaveAndAvx || (_xgetbv(0) & XmmYmmState) != XmmYmmState)
	{
		return false;
	}
	__cpuidex(Registers, ExtendedFeatureLeaf, 0);
	return (Registers[Ebx] & Avx2) != 0;
#else
	return __builtin_cpu_supports("avx2") != 0;
#endif
}
#endif
}
