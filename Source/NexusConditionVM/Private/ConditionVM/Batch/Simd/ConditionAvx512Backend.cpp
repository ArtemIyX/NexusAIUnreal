#include "ConditionAvx512Backend.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "ConditionWidthStaging.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <immintrin.h>
#include <limits>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

#if defined(__clang__) || defined(__GNUC__)
#define NEXUSCONDITIONVM_WIDTH_TARGET __attribute__((target("avx512f")))
#define NEXUSCONDITIONVM_WIDTH_ENTRY __attribute__((target("avx512f"), noinline))
#else
#define NEXUSCONDITIONVM_WIDTH_TARGET
#define NEXUSCONDITIONVM_WIDTH_ENTRY __declspec(noinline)
#endif

namespace Nexus::ConditionVM
{
bool FConditionAvx512Backend::CanUse() noexcept
{
	static const bool bHasAvx512 = Detect();
	return bHasAvx512;
}

bool FConditionAvx512Backend::Detect() noexcept
{
	constexpr unsigned FullVectorState = (1U << 1) | (1U << 2) | (1U << 5) | (1U << 6) | (1U << 7);
#if defined(_MSC_VER)
	constexpr int MaxLeaf = 0;
	constexpr int FeatureLeaf = 1;
	constexpr int ExtendedFeatureLeaf = 7;
	constexpr std::size_t Eax = 0;
	constexpr std::size_t Ebx = 1;
	constexpr std::size_t Ecx = 2;
	constexpr int OsXSaveAndAvx = (1 << 27) | (1 << 28);
	constexpr int Avx512F = 1 << 16;
	int Registers[4]{};
	__cpuid(Registers, MaxLeaf);
	if (Registers[Eax] < ExtendedFeatureLeaf)
	{
		return false;
	}
	__cpuid(Registers, FeatureLeaf);
	if ((Registers[Ecx] & OsXSaveAndAvx) != OsXSaveAndAvx)
	{
		return false;
	}
	__cpuidex(Registers, ExtendedFeatureLeaf, 0);
	return (Registers[Ebx] & Avx512F) != 0 && (_xgetbv(0) & FullVectorState) == FullVectorState;
#else
	if (__builtin_cpu_supports("avx512f") == 0)
	{
		return false;
	}
	unsigned State;
	unsigned UpperState;
	__asm__ volatile("xgetbv" : "=a"(State), "=d"(UpperState) : "c"(0));
	return (State & FullVectorState) == FullVectorState;
#endif
}

class FConditionAvx512Ops
{
public:
	using FVector = __m512i;

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Broadcast(const std::uint32_t Value) noexcept
	{
		return _mm512_set1_epi32(std::bit_cast<std::int32_t>(Value));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector And(const FVector Left, const FVector Right) noexcept
	{
		return _mm512_and_si512(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Or(const FVector Left, const FVector Right) noexcept
	{
		return _mm512_or_si512(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Xor(const FVector Left, const FVector Right) noexcept
	{
		return _mm512_xor_si512(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET bool Any(const FVector Value) noexcept
	{
		return _mm512_test_epi32_mask(Value, Value) != 0;
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Blend(
		const FVector Left, const FVector Right, const FVector Mask) noexcept
	{
		return _mm512_mask_blend_epi32(_mm512_test_epi32_mask(Mask, Mask), Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector CompareInteger(
		const EConditionOpcode Opcode, const FVector Left, const FVector Right) noexcept
	{
		switch (Opcode)
		{
			case EConditionOpcode::CompareLess:
				return Expand(_mm512_cmp_epi32_mask(Left, Right, _MM_CMPINT_LT));
			case EConditionOpcode::CompareLessEqual:
				return Expand(_mm512_cmp_epi32_mask(Left, Right, _MM_CMPINT_LE));
			case EConditionOpcode::CompareGreater:
				return Expand(_mm512_cmp_epi32_mask(Right, Left, _MM_CMPINT_LT));
			case EConditionOpcode::CompareGreaterEqual:
				return Expand(_mm512_cmp_epi32_mask(Right, Left, _MM_CMPINT_LE));
			case EConditionOpcode::CompareEqual:
				return Expand(_mm512_cmp_epi32_mask(Left, Right, _MM_CMPINT_EQ));
			case EConditionOpcode::CompareNotEqual:
				return Expand(_mm512_cmp_epi32_mask(Left, Right, _MM_CMPINT_NE));
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return _mm512_setzero_si512();
		}
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector CompareFloat(
		const EConditionOpcode Opcode, const FVector LeftBits, const FVector RightBits) noexcept
	{
		const __m512 Left = _mm512_castsi512_ps(LeftBits);
		const __m512 Right = _mm512_castsi512_ps(RightBits);
		switch (Opcode)
		{
			case EConditionOpcode::CompareLess:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_LT_OQ));
			case EConditionOpcode::CompareLessEqual:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_LE_OQ));
			case EConditionOpcode::CompareGreater:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_GT_OQ));
			case EConditionOpcode::CompareGreaterEqual:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_GE_OQ));
			case EConditionOpcode::CompareEqual:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_EQ_OQ));
			case EConditionOpcode::CompareNotEqual:
				return Expand(_mm512_cmp_ps_mask(Left, Right, _CMP_NEQ_OQ));
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return _mm512_setzero_si512();
		}
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector ComputeFloatBinary(
		const EConditionOpcode Opcode, const FVector LeftBits, const FVector RightBits) noexcept
	{
		const __m512 Left = _mm512_castsi512_ps(LeftBits);
		const __m512 Right = _mm512_castsi512_ps(RightBits);
		switch (Opcode)
		{
			case EConditionOpcode::Add:
				return _mm512_castps_si512(_mm512_add_ps(Left, Right));
			case EConditionOpcode::Subtract:
				return _mm512_castps_si512(_mm512_sub_ps(Left, Right));
			case EConditionOpcode::Multiply:
				return _mm512_castps_si512(_mm512_mul_ps(Left, Right));
			case EConditionOpcode::Divide:
				return _mm512_castps_si512(_mm512_div_ps(Left, Right));
			case EConditionOpcode::Min:
				return _mm512_mask_blend_epi32(_mm512_cmp_ps_mask(Right, Left, _CMP_LT_OQ), LeftBits, RightBits);
			case EConditionOpcode::Max:
				return _mm512_mask_blend_epi32(_mm512_cmp_ps_mask(Left, Right, _CMP_LT_OQ), LeftBits, RightBits);
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return LeftBits;
		}
	}

private:
	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Expand(const __mmask16 Mask) noexcept
	{
		return _mm512_maskz_set1_epi32(Mask, -1);
	}
};
}

#define NEXUSCONDITIONVM_WIDTH_BACKEND FConditionAvx512Backend
#define NEXUSCONDITIONVM_WIDTH_INTERPRETER FConditionAvx512Interpreter
#define NEXUSCONDITIONVM_WIDTH_OPS FConditionAvx512Ops
#include "ConditionWidthInterpreter.inl"

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_WIDTH_ENTRY bool FConditionAvx512Backend::Evaluate(
	const std::span<const FConditionInstruction> Instructions, const FConditionLayoutBindings& Layouts,
	const FContexts Contexts, FWords& OutWords) noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_VectorPacket16);
	FConditionAvx512Interpreter Interpreter;
	return Interpreter.Evaluate(Instructions, Layouts, Contexts, OutWords);
}
}

#undef NEXUSCONDITIONVM_WIDTH_OPS
#undef NEXUSCONDITIONVM_WIDTH_INTERPRETER
#undef NEXUSCONDITIONVM_WIDTH_BACKEND
#undef NEXUSCONDITIONVM_WIDTH_ENTRY
#undef NEXUSCONDITIONVM_WIDTH_TARGET
#endif
