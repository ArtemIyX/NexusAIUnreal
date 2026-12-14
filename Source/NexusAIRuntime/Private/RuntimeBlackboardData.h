#pragma once
#include "RuntimeBlackboardState.h"
#include "RuntimeConditionBundleCatalogState.h"
#include "Blackboard/BlackboardBoard.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>
namespace Nexus::AIRuntime
{
struct alignas(16) FRuntimeBlackboardBlock
{
	std::array<std::byte, 16> Bytes{};
};
struct FRuntimeBlackboardSlot
{
	FRuntimeBoardKey Key;
	Blackboard::EBlackboardKind Kind = Blackboard::EBlackboardKind::Agent;
	ConditionVM::FConditionBundleLease Bundle;
	std::array<Blackboard::FBlackboardBoard, 2> Boards;
	std::array<FRuntimeBoardWriterBinding, BlackboardMaxWriterBindings> Writers{};
	FRuntimeBoardRevision Revision;
	std::uint32_t WriterCount = 0, Active = 0;
	bool bUsed = false, bDirty = false;
};
struct FRuntimeBlackboardSource
{
	FAgentSourceKey Key;
	std::uint32_t Writes = 0, Evaluations = 0, ProjectionRows = 0, NextWrites = 0, PendingCount = 0;
	bool bUsed = false;
};
struct FRuntimeBlackboardPending
{
	FRuntimeRequestKey Request;
	FRuntimeBoardKey Agent, Squad;
	ConditionVM::FConditionBundleLease Bundle;
	std::uint64_t Program = 0, ExpectedEpoch = 0;
	std::uint32_t Cost = 0, Source = 0;
	ConditionVM::FConditionEventMask PendingEvents = 0;
	bool bUsed = false;
};
struct FRuntimeBlackboardDeferredWrite
{
	FAgentSourceKey Source;
	FRuntimeBoardKey Board;
	ConditionVM::FConditionBundleKey Bundle;
	FRuntimeBoardFieldValue Field;
};
struct FRuntimeBlackboardData
{
	FRuntimeBlackboardState* Owner = nullptr;
	FRuntimeBlackboardConfig Config;
	FRuntimeBlackboardSeeds Seeds;
	FRuntimeConditionBundleCatalogState* Catalog = nullptr;
	FRuntimeBlackboardBindingsLease Bindings;
	RuntimeSupport::FBuffer<FRuntimeBlackboardSlot> Boards;
	RuntimeSupport::FBuffer<FRuntimeBlackboardSource> Sources;
	RuntimeSupport::FBuffer<FRuntimeBlackboardBlock> Storage;
	RuntimeSupport::FBuffer<FRuntimeBlackboardPending> Pending;
	RuntimeSupport::FBuffer<FRuntimeBlackboardDeferredWrite> DeferredWrites;
	RuntimeSupport::FBuffer<FRuntimeBlackboardBoard> OutputBoards;
	RuntimeSupport::FBuffer<FRuntimeBoardFieldValue> OutputValues;
	RuntimeSupport::FBuffer<FRuntimeBlackboardEvaluation> OutputEvaluations;
	RuntimeSupport::FBuffer<std::byte> Output;
	std::array<FRuntimeBoardWriterBinding, BlackboardMaxWriterBindings> DecodeWriters{};
	std::array<FRuntimeBoardFieldValue, BlackboardMaxBatchWrites> DecodeWrites{};
	std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> ReplyValues{};
	std::array<std::byte, BlackboardReplyBytes> ReplyBytes{};
	FRuntimeBlackboardCounters Counters;
	std::uint64_t Tick = 0, Epoch = 0;
	std::uint32_t VisiblePrefix = 0, Stride = 0, UsedWrites = 0, DeferredCount = 0, ReservedProjectionRows = 0, NextSource = 0;
	std::uint32_t EvaluationCount = 0, BoardCount = 0, ValueCount = 0;
	bool bClosed = false, bPristine = true, bCollecting = false;
	[[nodiscard]] std::uint32_t Find(FRuntimeBoardKey) const noexcept;
	[[nodiscard]] std::uint32_t SourceIndex(FAgentSourceKey, bool Create) noexcept;
	[[nodiscard]] std::span<std::byte> Bytes(std::uint32_t Board, std::uint32_t Buffer) noexcept;
	[[nodiscard]] const Blackboard::FBlackboardLayout& Layout(const FRuntimeBlackboardSlot&) const noexcept;
	[[nodiscard]] EBlackboardDisposition ValidateWrites(FAgentSourceKey, std::uint64_t Producer, const FRuntimeBlackboardSlot&,
														std::span<const FRuntimeBoardFieldValue>) const noexcept;
	[[nodiscard]] EBlackboardDisposition Write(FAgentSourceKey, std::uint64_t Producer, FRuntimeBoardKey, ConditionVM::FConditionBundleKey,
											   std::span<const FRuntimeBoardFieldValue>) noexcept;
	[[nodiscard]] EBlackboardDisposition Read(FRuntimeBoardKey, std::span<FRuntimeBoardFieldValue>, FRuntimeBoardRevision&,
											  std::size_t&) const noexcept;
	[[nodiscard]] FRuntimeBlackboardReply Command(FStageContext&, FAgentSourceKey, const FRuntimeBlackboardCommand&) noexcept;
	[[nodiscard]] ERuntimeStatus Reply(FStageContext&, FRuntimeRequestKey, const FRuntimeBlackboardReply&) noexcept;
	void Remove(FRuntimeBoardKey) noexcept;
	void RemoveSource(FAgentSourceKey) noexcept;
	void Gather() noexcept;
	void ErasePending(std::uint32_t Source, std::uint32_t Offset) noexcept;
};
} // namespace Nexus::AIRuntime
