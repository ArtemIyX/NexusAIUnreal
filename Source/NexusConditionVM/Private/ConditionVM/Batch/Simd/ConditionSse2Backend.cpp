#include "ConditionSse2Backend.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "ConditionWidthStaging.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <emmintrin.h>
#include <limits>

#if defined(__clang__) || defined(__GNUC__)
#define NEXUSCONDITIONVM_WIDTH_TARGET __attribute__((target("sse2")))
#define NEXUSCONDITIONVM_WIDTH_ENTRY __attribute__((target("sse2"), noinline))
#else
#define NEXUSCONDITIONVM_WIDTH_TARGET
#define NEXUSCONDITIONVM_WIDTH_ENTRY __declspec(noinline)
#endif

namespace Nexus::ConditionVM
{
class FConditionSse2Ops
{
public:
	using FVector = __m128i;

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Broadcast(const std::uint32_t Value) noexcept
	{
		return _mm_set1_epi32(std::bit_cast<std::int32_t>(Value));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector And(const FVector Left, const FVector Right) noexcept
	{
		return _mm_and_si128(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Or(const FVector Left, const FVector Right) noexcept
	{
		return _mm_or_si128(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Xor(const FVector Left, const FVector Right) noexcept
	{
		return _mm_xor_si128(Left, Right);
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET bool Any(const FVector Value) noexcept
	{
		return _mm_movemask_epi8(Value) != 0;
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Blend(
		const FVector Left, const FVector Right, const FVector Mask) noexcept
	{
		return _mm_or_si128(_mm_and_si128(Mask, Right), _mm_andnot_si128(Mask, Left));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector CompareInteger(
		const EConditionOpcode Opcode, const FVector Left, const FVector Right) noexcept
	{
		switch (Opcode)
		{
			case EConditionOpcode::CompareLess:
				return _mm_cmpgt_epi32(Right, Left);
			case EConditionOpcode::CompareLessEqual:
				return Invert(_mm_cmpgt_epi32(Left, Right));
			case EConditionOpcode::CompareGreater:
				return _mm_cmpgt_epi32(Left, Right);
			case EConditionOpcode::CompareGreaterEqual:
				return Invert(_mm_cmpgt_epi32(Right, Left));
			case EConditionOpcode::CompareEqual:
				return _mm_cmpeq_epi32(Left, Right);
			case EConditionOpcode::CompareNotEqual:
				return Invert(_mm_cmpeq_epi32(Left, Right));
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return _mm_setzero_si128();
		}
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector CompareFloat(
		const EConditionOpcode Opcode, const FVector LeftBits, const FVector RightBits) noexcept
	{
		const __m128 Left = _mm_castsi128_ps(LeftBits);
		const __m128 Right = _mm_castsi128_ps(RightBits);
		switch (Opcode)
		{
			case EConditionOpcode::CompareLess:
				return _mm_castps_si128(_mm_cmplt_ps(Left, Right));
			case EConditionOpcode::CompareLessEqual:
				return _mm_castps_si128(_mm_cmple_ps(Left, Right));
			case EConditionOpcode::CompareGreater:
				return _mm_castps_si128(_mm_cmplt_ps(Right, Left));
			case EConditionOpcode::CompareGreaterEqual:
				return _mm_castps_si128(_mm_cmple_ps(Right, Left));
			case EConditionOpcode::CompareEqual:
				return _mm_castps_si128(_mm_cmpeq_ps(Left, Right));
			case EConditionOpcode::CompareNotEqual:
				return _mm_castps_si128(_mm_cmpneq_ps(Left, Right));
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return _mm_setzero_si128();
		}
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector ComputeFloatBinary(
		const EConditionOpcode Opcode, const FVector LeftBits, const FVector RightBits) noexcept
	{
		const __m128 Left = _mm_castsi128_ps(LeftBits);
		const __m128 Right = _mm_castsi128_ps(RightBits);
		switch (Opcode)
		{
			case EConditionOpcode::Add:
				return _mm_castps_si128(_mm_add_ps(Left, Right));
			case EConditionOpcode::Subtract:
				return _mm_castps_si128(_mm_sub_ps(Left, Right));
			case EConditionOpcode::Multiply:
				return _mm_castps_si128(_mm_mul_ps(Left, Right));
			case EConditionOpcode::Divide:
				return _mm_castps_si128(_mm_div_ps(Left, Right));
			case EConditionOpcode::Min:
				return Blend(LeftBits, RightBits, _mm_castps_si128(_mm_cmplt_ps(Right, Left)));
			case EConditionOpcode::Max:
				return Blend(LeftBits, RightBits, _mm_castps_si128(_mm_cmplt_ps(Left, Right)));
			default:
				NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
				return LeftBits;
		}
	}

private:
	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Invert(const FVector Mask) noexcept
	{
		return _mm_xor_si128(Mask, _mm_set1_epi32(-1));
	}
};
}

#define NEXUSCONDITIONVM_WIDTH_BACKEND FConditionSse2Backend
#define NEXUSCONDITIONVM_WIDTH_INTERPRETER FConditionSse2Interpreter
#define NEXUSCONDITIONVM_WIDTH_OPS FConditionSse2Ops
#include "ConditionWidthInterpreter.inl"

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_WIDTH_ENTRY bool FConditionSse2Backend::Evaluate(
	const std::span<const FConditionInstruction> Instructions, const FConditionLayoutBindings& Layouts,
	const FContexts Contexts, FWords& OutWords) noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_VectorPacket4);
	FConditionSse2Interpreter Interpreter;
	return Interpreter.Evaluate(Instructions, Layouts, Contexts, OutWords);
}
}

#undef NEXUSCONDITIONVM_WIDTH_OPS
#undef NEXUSCONDITIONVM_WIDTH_INTERPRETER
#undef NEXUSCONDITIONVM_WIDTH_BACKEND
#undef NEXUSCONDITIONVM_WIDTH_ENTRY
#undef NEXUSCONDITIONVM_WIDTH_TARGET
#endif
