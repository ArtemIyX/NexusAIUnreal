#include "ConditionVM/ConditionProgram.h"

#include "ConditionBatchBackend.h"
#include "ConditionBatchBindings.h"
#include "ConditionBatchStaging.h"
#include "ConditionInstruction.h"
#include "ConditionVmInsights.h"

#include <bit>
#include <type_traits>

namespace Nexus::ConditionVM
{
bool FConditionProgram::CanUseBatchSimd() const noexcept
{
	return bIsPrepared && bIsBranchless && FConditionBatchBackend::CanUseAvx2();
}

bool FConditionProgram::EvaluateBatch(const std::span<const FConditionContext> Contexts,
	const std::span<FConditionBatchLane<bool>> OutLanes) const noexcept
{
	return EvaluateBatchTyped(Contexts, OutLanes);
}

bool FConditionProgram::EvaluateBatch(const std::span<const FConditionContext> Contexts,
	const std::span<FConditionBatchLane<float>> OutLanes) const noexcept
{
	return EvaluateBatchTyped(Contexts, OutLanes);
}

template <typename T>
bool FConditionProgram::EvaluateBatchTyped(
	const std::span<const FConditionContext> Contexts, const std::span<FConditionBatchLane<T>> OutLanes) const noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_Batch);
	if (OutLanes.size() < Contexts.size())
	{
		return false;
	}
	constexpr EConditionResultKind Kind =
		std::is_same_v<T, bool> ? EConditionResultKind::Bool : EConditionResultKind::Float32;
	constexpr std::size_t Width = FConditionBatchPacket::LaneCount;
	const bool bCanVectorize = Contexts.size() >= Width && ResultKind == Kind && CanUseBatchSimd();
	const std::size_t PacketEnd = bCanVectorize ? Contexts.size() - Contexts.size() % Width : 0;
	std::size_t Index = 0;
	for (; Index < PacketEnd; Index += Width)
	{
		const FConditionBatchPacket::FContexts Packet = Contexts.subspan(Index).first<Width>();
		FConditionBatchPacket::FWords Words;
		const std::span<FConditionBatchLane<T>> Output = OutLanes.subspan(Index, Width);
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
		FConditionBatchBindings Inputs{Packet};
		const bool bHasValidInputs = FConditionBatchStaging::Bind(Layouts, Inputs);
#else
		const FConditionBatchPacket::FInputs Inputs = Packet;
		const bool bHasValidInputs = CheckPacketInputs(Packet, Kind);
#endif
		if (!bHasValidInputs || !FConditionBatchBackend::Evaluate(Instructions, Inputs, Words))
		{
			EvaluateBatchScalar(Packet, Output);
			continue;
		}
		for (std::size_t Lane = 0; Lane < Width; ++Lane)
		{
			if constexpr (std::is_same_v<T, bool>)
			{
				Output[Lane] = {Words[Lane] != 0, {}};
			}
			else
			{
				Output[Lane] = {std::bit_cast<float>(Words[Lane]), {}};
			}
		}
	}
	EvaluateBatchScalar(Contexts.subspan(Index), OutLanes.subspan(Index));
	return true;
}

template <typename T>
void FConditionProgram::EvaluateBatchScalar(
	const std::span<const FConditionContext> Contexts, const std::span<FConditionBatchLane<T>> OutLanes) const noexcept
{
	if (Contexts.empty())
	{
		return;
	}
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_ScalarFallback);
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		OutLanes[Index].Diagnostic = Evaluate(Contexts[Index], OutLanes[Index].Value);
	}
}

bool FConditionProgram::CheckPacketInputs(
	const std::span<const FConditionContext> Contexts, const EConditionResultKind Kind) const noexcept
{
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_PacketPreflight);
	for (const FConditionContext& Context : Contexts)
	{
		if (CheckInputs(Context, Kind).Error != EConditionEvalError::None)
		{
			return false;
		}
	}
	return true;
}
}
