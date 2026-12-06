#include "ConditionVM/ConditionProgram.h"

#include "ConditionVM/Batch/Simd/ConditionAvx512Backend.h"
#include "ConditionBatchBackend.h"
#include "ConditionBatchBindings.h"
#include "ConditionBatchOutput.h"
#include "ConditionBatchStaging.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Batch/Simd/ConditionSse2Backend.h"
#include "ConditionVM/ConditionVmInsights.h"

#include <type_traits>

namespace Nexus::ConditionVM
{
bool FConditionProgram::CanUseBatchSimd() const noexcept
{
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	return bIsPrepared && (bIsBranchless || FConditionBatchBackend::CanUseAvx2());
#else
	return bIsPrepared && bIsBranchless && FConditionBatchBackend::CanUseAvx2();
#endif
}

bool FConditionProgram::EvaluateBatch(const std::span<const FConditionContext> Contexts,
	const std::span<FConditionBatchLane<bool>> OutLanes) const noexcept
{
	TConditionBatchOutput<bool, true> Output(OutLanes);
	return EvaluateBatchTyped(Contexts, Output);
}

bool FConditionProgram::EvaluateBatch(const std::span<const FConditionContext> Contexts,
	const std::span<FConditionBatchLane<float>> OutLanes) const noexcept
{
	TConditionBatchOutput<float, true> Output(OutLanes);
	return EvaluateBatchTyped(Contexts, Output);
}

FConditionBatchValuesResult FConditionProgram::EvaluateBatchValues(const std::span<const FConditionContext> Contexts,
	const std::span<bool> OutValues, const std::span<FConditionBatchFailure> OutFailures) const noexcept
{
	TConditionBatchOutput<bool, false> Output(OutValues, OutFailures);
	const bool bHasValueCapacity = EvaluateBatchTyped(Contexts, Output);
	return {bHasValueCapacity, Output.GetFailureCount()};
}

FConditionBatchValuesResult FConditionProgram::EvaluateBatchValues(const std::span<const FConditionContext> Contexts,
	const std::span<float> OutValues, const std::span<FConditionBatchFailure> OutFailures) const noexcept
{
	TConditionBatchOutput<float, false> Output(OutValues, OutFailures);
	const bool bHasValueCapacity = EvaluateBatchTyped(Contexts, Output);
	return {bHasValueCapacity, Output.GetFailureCount()};
}

bool FConditionProgram::EvaluateBatchColumns(
	const FConditionBatchColumns& Columns, const std::span<FConditionBatchLane<bool>> OutLanes) const noexcept
{
	TConditionBatchOutput<bool, true> Output(OutLanes);
	return Columns.Program == this && EvaluateBatchTyped<bool, true, true>(Columns.Contexts, Output, Columns.Words);
}

bool FConditionProgram::EvaluateBatchColumns(
	const FConditionBatchColumns& Columns, const std::span<FConditionBatchLane<float>> OutLanes) const noexcept
{
	TConditionBatchOutput<float, true> Output(OutLanes);
	return Columns.Program == this && EvaluateBatchTyped<float, true, true>(Columns.Contexts, Output, Columns.Words);
}

template <typename T, bool bHasLaneDiagnostics, bool bUseColumns>
bool FConditionProgram::EvaluateBatchTyped(const std::span<const FConditionContext> Contexts,
	TConditionBatchOutput<T, bHasLaneDiagnostics>& Output,
	[[maybe_unused]] const std::span<const std::uint32_t> ColumnWords) const noexcept
{
	NEXUSCONDITIONVM_CPU_SCOPE(NexusConditionVM_Batch);
	if (Output.GetCapacity() < Contexts.size())
	{
		return false;
	}
	constexpr EConditionResultKind Kind =
		std::is_same_v<T, bool> ? EConditionResultKind::Bool : EConditionResultKind::Float32;
	constexpr std::size_t Width = FConditionBatchPacket::LaneCount;
	const bool bHasMatchingProgram = bIsPrepared && ResultKind == Kind;
#if NEXUSCONDITIONVM_BATCH_MODE == 2
	if constexpr (std::is_same_v<T, bool>)
	{
		if (BatchLiteralResult.has_value())
		{
			for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
			{
				Output.StoreSuccess(Lane, *BatchLiteralResult);
			}
			return true;
		}
	}
#endif
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	const bool bCanVectorize = Contexts.size() >= Width && bHasMatchingProgram && FConditionBatchBackend::CanUseAvx2();
#else
	const bool bCanVectorize = Contexts.size() >= Width && bHasMatchingProgram && CanUseBatchSimd();
#endif
	const std::size_t PacketEnd = bCanVectorize ? Contexts.size() - Contexts.size() % Width : 0;
	std::size_t Index = 0;
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	constexpr std::size_t WideWidth = FConditionAvx512Backend::LaneCount;
	const bool bCanUseWide =
		!bUseColumns && bCanVectorize && bIsBranchless && PacketEnd >= WideWidth && FConditionAvx512Backend::CanUse();
#endif
	while (Index < PacketEnd)
	{
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
		if (bCanUseWide && Index % WideWidth == 0 && PacketEnd - Index >= WideWidth)
		{
			const FConditionAvx512Backend::FContexts WidePacket = Contexts.subspan(Index).first<WideWidth>();
			FConditionAvx512Backend::FWords WideWords;
			if (FConditionAvx512Backend::Evaluate(Instructions, Layouts, WidePacket, WideWords))
			{
				Output.StoreWords(Index, WideWords);
				Index += WideWidth;
				continue;
			}
			// Retry a rejected wide packet in AVX2 packets so isolated faults retain vector results.
		}
#endif
		const FConditionBatchPacket::FContexts Packet = Contexts.subspan(Index).first<Width>();
		FConditionBatchPacket::FWords Words;
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
		FConditionBatchBindings Inputs{Packet};
		if constexpr (bUseColumns)
		{
			if (!ColumnWords.empty())
			{
				Inputs.ColumnWords = ColumnWords.data() + Index;
				Inputs.ColumnStride = Contexts.size();
			}
		}
		const bool bHasValidInputs = (bUseColumns && Inputs.ColumnWords != nullptr)
								  || FConditionBatchStaging::Bind(Layouts, Inputs) != FConditionBatchPacket::AllLanes;
#else
		const FConditionBatchPacket::FInputs Inputs = Packet;
		const bool bHasValidInputs = CheckPacketInputs(Packet, Kind);
#endif
		const FConditionBatchPacket::FMask FailedLanes =
			bHasValidInputs ? FConditionBatchBackend::Evaluate(Instructions, Inputs, Words, bIsBranchless)
							: FConditionBatchPacket::AllLanes;
		if (FailedLanes == FConditionBatchPacket::AllLanes)
		{
			EvaluateBatchScalar(Packet, Output, Index);
			Index += Width;
			continue;
		}
		if (FailedLanes == 0)
		{
			Output.StoreWords(Index, Words);
			Index += Width;
			continue;
		}
		for (std::size_t Lane = 0; Lane < Width; ++Lane)
		{
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
			if ((FailedLanes & FConditionBatchPacket::LaneBit(Lane)) != 0)
			{
				EvaluateBatchScalar(Packet.subspan(Lane, 1), Output, Index + Lane);
				continue;
			}
#endif
			Output.StoreWord(Index + Lane, Words[Lane]);
		}
		Index += Width;
	}
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	if (bHasMatchingProgram && bIsBranchless)
	{
		constexpr std::size_t TailWidth = FConditionSse2Backend::LaneCount;
		for (; Contexts.size() - Index >= TailWidth; Index += TailWidth)
		{
			const FConditionSse2Backend::FContexts TailPacket = Contexts.subspan(Index).first<TailWidth>();
			FConditionSse2Backend::FWords TailWords;
			if (FConditionSse2Backend::Evaluate(Instructions, Layouts, TailPacket, TailWords))
			{
				Output.StoreWords(Index, TailWords);
			}
			else
			{
				EvaluateBatchScalar(TailPacket, Output, Index);
			}
		}
	}
#endif
	EvaluateBatchScalar(Contexts.subspan(Index), Output, Index);
	return true;
}

template <typename T, bool bHasLaneDiagnostics>
void FConditionProgram::EvaluateBatchScalar(const std::span<const FConditionContext> Contexts,
	TConditionBatchOutput<T, bHasLaneDiagnostics>& Output, const std::size_t FirstLane) const noexcept
{
	if (Contexts.empty())
	{
		return;
	}
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_ScalarFallback);
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		const std::size_t Lane = FirstLane + Index;
		const FConditionEvalDiagnostic Diagnostic = Evaluate(Contexts[Index], Output.GetValue(Lane));
		Output.StoreDiagnostic(Lane, Diagnostic);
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