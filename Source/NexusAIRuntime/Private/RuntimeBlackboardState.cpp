#include "RuntimeBlackboardState.h"
#include "RuntimeBlackboardData.h"
#include <algorithm>
#include <cstring>
#include <limits>
namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardPreparation
{
inline constexpr std::uint32_t MaxSources = 64, MaxElements = 4096, MaxRows = 65536, MaxStride = 65520;
inline constexpr std::size_t FrameHeader = 76, BoardHeader = 105, FieldBytes = 7, EvaluationBytes = 171;
template <class T> bool Charge(std::size_t& Total, std::size_t Count) noexcept
{
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (SIZE_MAX - Total) / sizeof(T))
	{
		return false;
	}
	Total += Count * sizeof(T);
	return true;
}
} // namespace RuntimeBlackboardPreparation
FRuntimeBlackboardState::FRuntimeBlackboardState() noexcept = default;
FRuntimeBlackboardState::~FRuntimeBlackboardState() noexcept = default;
ERuntimeStatus FRuntimeBlackboardState::Measure(const FRuntimeBlackboardConfig& C, std::size_t& Out) noexcept
{
	using namespace RuntimeBlackboardPreparation;
	if (!C.bEnabled)
	{
		Out = 0;
		return ERuntimeStatus::Ready;
	}
	if (!C.MaxSources || C.MaxSources > MaxSources || !C.MaxBoards || C.MaxBoards > MaxElements || !C.MaxBoardsPerSource ||
		C.MaxBoardsPerSource > C.MaxBoards || !C.MaxFields || C.MaxFields > BlackboardMaxFields || !C.MaxAgentStride ||
		C.MaxAgentStride > MaxStride || C.MaxAgentStride % 16 || !C.MaxSquadStride || C.MaxSquadStride > MaxStride ||
		C.MaxSquadStride % 16 || !C.MaxBatchWrites || C.MaxBatchWrites > BlackboardMaxBatchWrites || C.MaxBatchWrites > C.MaxFields ||
		C.WritesPerSource < C.MaxBatchWrites || C.WritesPerSource > MaxRows || C.WritesPerTick < C.MaxBatchWrites ||
		C.WritesPerTick > MaxRows || !C.EvaluationsPerSource || C.EvaluationsPerSource > MaxElements || !C.EvaluationsPerTick ||
		C.EvaluationsPerTick > MaxElements || !C.InstructionsPerTick || C.InstructionsPerTick > MaxRows || !C.PendingEvaluationsPerSource ||
		C.PendingEvaluationsPerSource > MaxElements || C.MaxOutputBytes > BlackboardMaxFrameBytes)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	const auto Worst = FrameHeader + std::size_t(C.MaxBoards) * (BoardHeader + std::size_t(C.MaxFields) * FieldBytes) +
					   std::size_t(C.EvaluationsPerTick) * EvaluationBytes;
	if (Worst > C.MaxOutputBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::size_t Total = sizeof(FRuntimeBlackboardState) + sizeof(FRuntimeBlackboardData);
	const auto Stride = (std::max)(C.MaxAgentStride, C.MaxSquadStride);
	if (!Charge<FRuntimeBlackboardSlot>(Total, C.MaxBoards) || !Charge<FRuntimeBlackboardSource>(Total, C.MaxSources) ||
		!Charge<FRuntimeBlackboardBlock>(Total, std::size_t(C.MaxBoards) * 2 * (Stride / 16)) ||
		!Charge<FRuntimeBlackboardPending>(Total, std::size_t(C.MaxSources) * C.PendingEvaluationsPerSource) ||
		!Charge<FRuntimeBlackboardDeferredWrite>(Total, C.WritesPerTick) || !Charge<FRuntimeBlackboardBoard>(Total, C.MaxBoards) ||
		!Charge<FRuntimeBoardFieldValue>(Total, std::size_t(C.MaxBoards) * C.MaxFields) ||
		!Charge<FRuntimeBlackboardEvaluation>(Total, C.EvaluationsPerTick) || !Charge<std::byte>(Total, C.MaxOutputBytes) ||
		Total > C.MaxReservedBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = Total;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeBlackboardState::Prepare(const FRuntimeBlackboardConfig& C, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
												const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& Catalog,
												const FRuntimeBlackboardBindingsLease& Bindings, FRuntimeBlackboardSeeds Seeds) noexcept
{
	std::size_t Bytes = 0;
	const auto Status = Measure(C, Bytes);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (!Instance || !DirectoryEpoch || !Seeds.NextBoard || (C.bEnabled && !Catalog))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!C.bEnabled)
	{
		Data.reset();
		return ERuntimeStatus::Ready;
	}
	std::uint32_t Reserved = 0;
	if (Bindings)
	{
		for (const auto& T : Bindings->GetTemplates())
		{
			if (T.Kind != ERuntimeBlackboardBindingKind::BeliefsProjection)
			{
				continue;
			}
			std::size_t SourceRows = 0;
			for (const auto& Other : Bindings->GetTemplates())
			{
				if (Other.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection && Other.Source == T.Source)
				{
					SourceRows += Other.Rows.size();
				}
			}
			if (SourceRows > C.WritesPerSource || T.Rows.size() > C.WritesPerTick - Reserved)
			{
				return ERuntimeStatus::CapacityExceeded;
			}
			Reserved += static_cast<std::uint32_t>(T.Rows.size());
		}
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeBlackboardData>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Candidate->Owner = this;
	Candidate->Config = C;
	Candidate->Seeds = Seeds;
	Candidate->Catalog = Catalog.get();
	Candidate->Bindings = Bindings;
	Candidate->Stride = (std::max)(C.MaxAgentStride, C.MaxSquadStride);
	Candidate->ReservedProjectionRows = Reserved;
	if (!Candidate->Boards.TryResize(C.MaxBoards) || !Candidate->Sources.TryResize(C.MaxSources) ||
		!Candidate->Storage.TryResize(std::size_t(C.MaxBoards) * 2 * (Candidate->Stride / 16)) ||
		!Candidate->Pending.TryResize(std::size_t(C.MaxSources) * C.PendingEvaluationsPerSource) ||
		!Candidate->DeferredWrites.TryResize(C.WritesPerTick) || !Candidate->OutputBoards.TryResize(C.MaxBoards) ||
		!Candidate->OutputValues.TryResize(std::size_t(C.MaxBoards) * C.MaxFields) ||
		!Candidate->OutputEvaluations.TryResize(C.EvaluationsPerTick) || !Candidate->Output.TryResize(C.MaxOutputBytes))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Data = std::move(Candidate);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeBlackboardState::PreflightSubject(FStageContext& C, FAgentRegistration R, FAgentLogicalKey& Key,
														 std::uint32_t& Slot) const noexcept
{
	return C.PreflightBlackboardSubject(R, Key, Slot);
}
void FRuntimeBlackboardState::CommitSubject(FStageContext& C, std::uint32_t Slot, FAgentRegistration R, FAgentLogicalKey& Out) noexcept
{
	C.CommitBlackboardSubject(Slot, R, Out);
}
ERuntimeStatus FRuntimeBlackboardState::ValidateSubject(FStageContext& C, FAgentLogicalKey Key) const noexcept
{
	return C.ValidateBlackboardSubject(Key);
}
ERuntimeStatus FRuntimeBlackboardState::RemoveSubject(FStageContext& C, FAgentLogicalKey Key) noexcept
{
	return C.RemoveBlackboardSubject(Key);
}
void FRuntimeBlackboardState::SetVisiblePrefix(std::uint32_t Prefix) noexcept
{
	if (Data)
	{
		Data->VisiblePrefix = Prefix;
	}
}
FRuntimeBlackboardSeeds FRuntimeBlackboardState::GetSeeds() const noexcept
{
	return Data ? Data->Seeds : FRuntimeBlackboardSeeds{};
}
bool FRuntimeBlackboardState::IsPristine() const noexcept
{
	return !Data || Data->bPristine;
}
ERuntimeStatus FRuntimeBlackboardState::SetSeeds(FRuntimeBlackboardSeeds Seeds) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (!Data->bPristine || !Seeds.NextBoard || Seeds.NextBoard < Data->Seeds.NextBoard)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	Data->Seeds = Seeds;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeBlackboardState::Shutdown(std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::Ready;
	}
	Data->Tick = Tick;
	Data->bClosed = true;
	for (auto& B : Data->Boards)
	{
		B = {};
	}
	for (auto& P : Data->Pending)
	{
		P = {};
	}
	Data->DeferredCount = 0;
	return ERuntimeStatus::Ready;
}
void FRuntimeBlackboardState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (Data)
	{
		Data->Tick = Tick;
		Data->RemoveSource(Source);
	}
}
void FRuntimeBlackboardState::OnAgentRemoved(FAgentLogicalKey Key, std::uint64_t Tick) noexcept
{
	if (!Data)
	{
		return;
	}
	Data->Tick = Tick;
	for (auto& B : Data->Boards)
	{
		if (B.bUsed && B.Key.Subject == Key)
		{
			Data->Remove(B.Key);
		}
	}
}
EBlackboardDisposition FRuntimeBlackboardState::ResolveBoard(FAgentSourceKey Source, std::uint64_t AgentId, std::uint64_t BoardId,
															 Blackboard::EBlackboardKind Kind, FRuntimeBoardKey& Out,
															 ConditionVM::FConditionBundleLease& OutBundle) const noexcept
{
	if (!Data || Data->bClosed)
	{
		return EBlackboardDisposition::Closed;
	}
	for (const auto& B : Data->Boards)
	{
		if (B.bUsed && B.Key.Subject.Source == Source && B.Key.Subject.Id == AgentId && B.Key.Id == BoardId && B.Kind == Kind)
		{
			Out = B.Key;
			OutBundle = B.Bundle;
			return EBlackboardDisposition::Ready;
		}
	}
	return EBlackboardDisposition::StaleBoard;
}
EBlackboardDisposition FRuntimeBlackboardState::ReadBoardValues(FRuntimeBoardKey Key, std::span<FRuntimeBoardFieldValue> Values,
																FRuntimeBoardRevision& OutRevision, std::size_t& OutCount) const noexcept
{
	return Data ? Data->Read(Key, Values, OutRevision, OutCount) : EBlackboardDisposition::Closed;
}
EBlackboardDisposition FRuntimeBlackboardState::ApplyProjectionWrites(std::uint64_t Producer, FRuntimeBoardKey Key,
																	  ConditionVM::FConditionBundleKey Bundle,
																	  std::span<const FRuntimeBoardFieldValue> Values) noexcept
{
	if (!Data || !Data->bCollecting || !Producer)
	{
		return EBlackboardDisposition::Closed;
	}
	return Data->Write(Key.Subject.Source, Producer, Key, Bundle, Values);
}
std::uint32_t FRuntimeBlackboardData::Find(FRuntimeBoardKey Key) const noexcept
{
	for (std::uint32_t I = 0; I < Boards.size(); ++I)
	{
		if (Boards[I].bUsed && Boards[I].Key == Key)
		{
			return I;
		}
	}
	return UINT32_MAX;
}
std::uint32_t FRuntimeBlackboardData::SourceIndex(FAgentSourceKey Key, bool Create) noexcept
{
	std::uint32_t Free = UINT32_MAX;
	for (std::uint32_t I = 0; I < Sources.size(); ++I)
	{
		if (Sources[I].bUsed && Sources[I].Key == Key)
		{
			return I;
		}
		if (!Sources[I].bUsed && Free == UINT32_MAX)
		{
			Free = I;
		}
	}
	if (!Create || Free == UINT32_MAX)
	{
		return UINT32_MAX;
	}
	auto& S = Sources[Free];
	S = {};
	S.Key = Key;
	S.bUsed = true;
	if (Bindings)
	{
		for (const auto& T : Bindings->GetTemplates())
		{
			if (T.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection && T.Source == Key)
			{
				S.ProjectionRows += static_cast<std::uint32_t>(T.Rows.size());
			}
		}
	}
	return Free;
}
std::span<std::byte> FRuntimeBlackboardData::Bytes(std::uint32_t Board, std::uint32_t Buffer) noexcept
{
	return std::as_writable_bytes(std::span{Storage}).subspan((std::size_t(Board) * 2 + Buffer) * Stride, Stride);
}
const Blackboard::FBlackboardLayout& FRuntimeBlackboardData::Layout(const FRuntimeBlackboardSlot& S) const noexcept
{
	return S.Kind == Blackboard::EBlackboardKind::Agent ? S.Bundle->GetAgentLayout() : S.Bundle->GetSquadLayout();
}
void FRuntimeBlackboardData::Remove(FRuntimeBoardKey Key) noexcept
{
	const auto I = Find(Key);
	if (I != UINT32_MAX)
	{
		Boards[I] = {};
	}
}
void FRuntimeBlackboardData::ErasePending(std::uint32_t Source, std::uint32_t Offset) noexcept
{
	auto& S = Sources[Source];
	const auto First = std::size_t(Source) * Config.PendingEvaluationsPerSource;
	for (std::uint32_t I = Offset; I + 1 < S.PendingCount; ++I)
	{
		Pending[First + I] = std::move(Pending[First + I + 1]);
	}
	Pending[First + --S.PendingCount] = {};
}
void FRuntimeBlackboardData::RemoveSource(FAgentSourceKey Source) noexcept
{
	for (auto& B : Boards)
	{
		if (B.bUsed && B.Key.Subject.Source == Source)
		{
			B = {};
		}
	}
	for (auto& P : Pending)
	{
		if (P.bUsed && Sources[P.Source].Key == Source)
		{
			P = {};
		}
	}
	const auto I = SourceIndex(Source, false);
	if (I != UINT32_MAX)
	{
		Sources[I] = {};
	}
}
} // namespace Nexus::AIRuntime
