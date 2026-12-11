#include "ConditionAvx2Ops.h"

#if NEXUSCONDITIONVM_HAS_AVX2
#include "NexusRuntimeSupport/NexusDiagnostics.h"

namespace Nexus::ConditionVM
{
NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Ops::Compare(
	const EConditionOpcode Opcode, const EConditionValueType Type, const __m256i Left, const __m256i Right) noexcept
{
	return Type == EConditionValueType::Float32
			 ? CompareFloat(Opcode, _mm256_castsi256_ps(Left), _mm256_castsi256_ps(Right))
			 : CompareInteger(Opcode, Left, Right);
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Ops::CompareInteger(
	const EConditionOpcode Opcode, const __m256i Left, const __m256i Right) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::CompareLess:
			return _mm256_cmpgt_epi32(Right, Left);
		case EConditionOpcode::CompareLessEqual:
			return Not(_mm256_cmpgt_epi32(Left, Right));
		case EConditionOpcode::CompareGreater:
			return _mm256_cmpgt_epi32(Left, Right);
		case EConditionOpcode::CompareGreaterEqual:
			return Not(_mm256_cmpgt_epi32(Right, Left));
		case EConditionOpcode::CompareEqual:
			return _mm256_cmpeq_epi32(Left, Right);
		case EConditionOpcode::CompareNotEqual:
			return Not(_mm256_cmpeq_epi32(Left, Right));
		default:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return _mm256_setzero_si256();
	}
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Ops::CompareFloat(
	const EConditionOpcode Opcode, const __m256 Left, const __m256 Right) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::CompareLess:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_LT_OQ));
		case EConditionOpcode::CompareLessEqual:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_LE_OQ));
		case EConditionOpcode::CompareGreater:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_GT_OQ));
		case EConditionOpcode::CompareGreaterEqual:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_GE_OQ));
		case EConditionOpcode::CompareEqual:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_EQ_OQ));
		case EConditionOpcode::CompareNotEqual:
			return _mm256_castps_si256(_mm256_cmp_ps(Left, Right, _CMP_NEQ_OQ));
		default:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return _mm256_setzero_si256();
	}
}

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Ops::ExpandLaneMask(const FConditionBatchPacket::FMask Mask) noexcept
{
	using FPacket = FConditionBatchPacket;
	static_assert(FPacket::LaneCount == 8);
	const __m256i LaneBits = _mm256_setr_epi32(FPacket::LaneBit(0), FPacket::LaneBit(1), FPacket::LaneBit(2),
		FPacket::LaneBit(3), FPacket::LaneBit(4), FPacket::LaneBit(5), FPacket::LaneBit(6), FPacket::LaneBit(7));
	return _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(static_cast<int>(Mask)), LaneBits), LaneBits);
}

NEXUSCONDITIONVM_AVX2_TARGET FConditionBatchPacket::FMask FConditionAvx2Ops::ApplyFloatBinary(
	const EConditionOpcode Opcode, const __m256i LeftBits, const __m256i RightBits, __m256i& OutBits,
	const FConditionBatchPacket::FMask ActiveLanes) noexcept
{
	__m256 Left = _mm256_castsi256_ps(LeftBits);
	__m256 Right = _mm256_castsi256_ps(RightBits);
	const bool bIsPartialPacket = ActiveLanes != FConditionBatchPacket::AllLanes;
	if (bIsPartialPacket)
	{
		const __m256 Active = _mm256_castsi256_ps(ExpandLaneMask(ActiveLanes));
		Left = _mm256_and_ps(Left, Active);
		Right = _mm256_and_ps(Right, Active);
	}
	FConditionBatchPacket::FMask ZeroLanes = 0;
	if (Opcode == EConditionOpcode::Divide)
	{
		const __m256 Zero = _mm256_cmp_ps(Right, _mm256_setzero_ps(), _CMP_EQ_OQ);
		ZeroLanes = ExtractLaneMask(_mm256_castps_si256(Zero)) & ActiveLanes;
		if (ZeroLanes != 0 || bIsPartialPacket)
		{
			Right = _mm256_blendv_ps(Right, _mm256_set1_ps(1.0F), Zero);
		}
	}
	const __m256i Bits = _mm256_castps_si256(ComputeFloatBinary(Opcode, Left, Right));
	constexpr int ExponentBits = 0x7F800000;
	const __m256i ExponentMask = _mm256_set1_epi32(ExponentBits);
	const __m256i NonFinite = _mm256_cmpeq_epi32(_mm256_and_si256(Bits, ExponentMask), ExponentMask);
	const FConditionBatchPacket::FMask NonFiniteLanes = ExtractLaneMask(NonFinite) & ActiveLanes;
	OutBits = NonFiniteLanes == 0 ? Bits : _mm256_andnot_si256(NonFinite, Bits);
	return ZeroLanes | NonFiniteLanes;
}
#else
NEXUSCONDITIONVM_AVX2_TARGET bool FConditionAvx2Ops::ApplyFloatBinary(
	const EConditionOpcode Opcode, const __m256i LeftBits, const __m256i RightBits, __m256i& OutBits) noexcept
{
	const __m256 Left = _mm256_castsi256_ps(LeftBits);
	const __m256 Right = _mm256_castsi256_ps(RightBits);
	if (Opcode == EConditionOpcode::Divide
		&& _mm256_movemask_ps(_mm256_cmp_ps(Right, _mm256_setzero_ps(), _CMP_EQ_OQ)) != 0)
	{
		return false;
	}
	const __m256i Bits = _mm256_castps_si256(ComputeFloatBinary(Opcode, Left, Right));
	constexpr int ExponentBits = 0x7F800000;
	const __m256i ExponentMask = _mm256_set1_epi32(ExponentBits);
	const __m256i NonFinite = _mm256_cmpeq_epi32(_mm256_and_si256(Bits, ExponentMask), ExponentMask);
	if (_mm256_movemask_ps(_mm256_castsi256_ps(NonFinite)) != 0)
	{
		return false;
	}
	OutBits = Bits;
	return true;
}
#endif

NEXUSCONDITIONVM_AVX2_TARGET __m256 FConditionAvx2Ops::ComputeFloatBinary(
	const EConditionOpcode Opcode, const __m256 Left, const __m256 Right) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::Add:
			return _mm256_add_ps(Left, Right);
		case EConditionOpcode::Subtract:
			return _mm256_sub_ps(Left, Right);
		case EConditionOpcode::Multiply:
			return _mm256_mul_ps(Left, Right);
		case EConditionOpcode::Divide:
			return _mm256_div_ps(Left, Right);
		case EConditionOpcode::Min:
			return _mm256_blendv_ps(Left, Right, _mm256_cmp_ps(Right, Left, _CMP_LT_OQ));
		case EConditionOpcode::Max:
			return _mm256_blendv_ps(Left, Right, _mm256_cmp_ps(Left, Right, _CMP_LT_OQ));
		default:
			NEXUS_CHECKF(false, "Unexpected condition bytecode operation");
			return Left;
	}
}

NEXUSCONDITIONVM_AVX2_TARGET __m256i FConditionAvx2Ops::ApplyFloatUnary(
	const EConditionOpcode Opcode, const __m256i Bits) noexcept
{
	if (Opcode == EConditionOpcode::Abs)
	{
		constexpr int MagnitudeBits = 0x7FFFFFFF;
		return _mm256_and_si256(Bits, _mm256_set1_epi32(MagnitudeBits));
	}
	NEXUS_CHECKF(Opcode == EConditionOpcode::Clamp01, "Unexpected unary condition opcode");
	const __m256 Value = _mm256_castsi256_ps(Bits);
	const __m256 Zero = _mm256_setzero_ps();
	const __m256 One = _mm256_set1_ps(1.0F);
	const __m256 Lower = _mm256_blendv_ps(Zero, Value, _mm256_cmp_ps(Value, Zero, _CMP_GT_OQ));
	return _mm256_castps_si256(_mm256_blendv_ps(Lower, One, _mm256_cmp_ps(Lower, One, _CMP_GT_OQ)));
}
}
#endif
