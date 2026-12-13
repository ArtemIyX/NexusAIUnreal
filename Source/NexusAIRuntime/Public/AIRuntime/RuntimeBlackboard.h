#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeAgents.h"
#include "AIRuntime/RuntimeAdmission.h"
#include "ConditionVM/ConditionBundle.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t BlackboardStageId = 8;
inline constexpr std::size_t BlackboardMaxFields = 64;
inline constexpr std::size_t BlackboardMaxBatchWrites = 64;
inline constexpr std::size_t BlackboardMaxWriterBindings = 64;
inline constexpr std::size_t BlackboardCommandBytes = 4096;
inline constexpr std::size_t BlackboardReplyBytes = 1024;
inline constexpr std::size_t BlackboardMaxFrameBytes = 65536;

struct FRuntimeBlackboardConfig
{
	bool bEnabled = false;
	std::uint32_t MaxSources = 4, MaxBoards = 32, MaxBoardsPerSource = 8, MaxFields = 64;
	std::uint32_t MaxAgentStride = 512, MaxSquadStride = 1024, MaxBatchWrites = 32;
	std::uint32_t WritesPerSource = 64, WritesPerTick = 256;
	std::uint32_t EvaluationsPerSource = 16, EvaluationsPerTick = 64, InstructionsPerTick = 16384;
	std::uint32_t PendingEvaluationsPerSource = 16, MaxOutputBytes = 65536;
	std::size_t MaxReservedBytes = 8 * 1024 * 1024;
	bool operator==(const FRuntimeBlackboardConfig&) const = default;
};
struct FRuntimeBlackboardSeeds
{
	std::uint64_t NextBoard = 1;
	bool operator==(const FRuntimeBlackboardSeeds&) const = default;
};
struct FRuntimeBoardKey
{
	FAgentLogicalKey Subject;
	std::uint64_t Id = 0, Incarnation = 0;
	bool operator==(const FRuntimeBoardKey&) const = default;
};
struct FRuntimeBoardRevision
{
	std::uint64_t Epoch = 0, CommitTick = 0, Revision = 0;
	ConditionVM::FConditionBundleKey Bundle;
	bool operator==(const FRuntimeBoardRevision&) const = default;
};
struct FRuntimeBoardValue
{
	Blackboard::EBlackboardValueType Type = Blackboard::EBlackboardValueType::Bool;
	std::uint32_t Bits = 0;
	bool operator==(const FRuntimeBoardValue&) const = default;
};
struct FRuntimeBoardFieldValue
{
	Blackboard::FBlackboardKeyId Field = 0;
	FRuntimeBoardValue Value;
	bool operator==(const FRuntimeBoardFieldValue&) const = default;
};
enum class EBlackboardWriterBinding : std::uint8_t
{
	ExternalPeer,
	RuntimeProjection
};
struct FRuntimeBoardWriterBinding
{
	Blackboard::FBlackboardWriterId Writer = 0;
	EBlackboardWriterBinding Kind = EBlackboardWriterBinding::ExternalPeer;
	FAgentSourceKey Peer;
	std::uint64_t Producer = 0;
	bool operator==(const FRuntimeBoardWriterBinding&) const = default;
};
enum class EBlackboardDisposition : std::uint8_t
{
	Ready,
	Pending,
	Forbidden,
	StaleSubject,
	StaleBoard,
	UnknownBundle,
	UnknownProgram,
	DuplicateSubject,
	DuplicateBoard,
	InvalidBinding,
	WriterMismatch,
	TypeMismatch,
	InvalidValue,
	DuplicateField,
	StaleRevision,
	Capacity,
	BudgetDeferred,
	BudgetTooSmall,
	EvaluationFailed,
	IdentityExhausted,
	Closed,
	Unsupported
};
enum class ERuntimeBlackboardCommand : std::uint8_t
{
	RegisterSubject,
	RemoveSubject,
	BindBoard,
	ReplaceBoard,
	RemoveBoard,
	WriteBatch,
	ReadBoard,
	Evaluate,
	ReadCounters
};
// Writer authority is fixed at binding. Wire bindings may only name the authenticated owning peer.
struct FRuntimeBlackboardCommand
{
	ERuntimeBlackboardCommand Kind = ERuntimeBlackboardCommand::ReadCounters;
	FAgentLogicalKey Subject;
	FRuntimeBoardKey Board, Squad;
	Blackboard::EBlackboardKind BoardKind = Blackboard::EBlackboardKind::Agent;
	ConditionVM::FConditionBundleKey Bundle;
	std::uint64_t Program = 0, ExpectedRevision = 0, ExpectedEpoch = 0;
	ConditionVM::FConditionEventMask PendingEvents = 0;
	std::span<const FRuntimeBoardWriterBinding> Writers;
	std::span<const FRuntimeBoardFieldValue> Writes;
};
struct FRuntimeBlackboardCounters
{
	std::uint64_t AcceptedWrites = 0, Rejected = 0, Evaluations = 0, EvaluationFailures = 0, Deferred = 0;
	bool operator==(const FRuntimeBlackboardCounters&) const = default;
};
struct FRuntimeBlackboardEvaluation
{
	FRuntimeRequestKey Request;
	FRuntimeBoardKey Agent, Squad;
	std::uint64_t Program = 0, Epoch = 0;
	EBlackboardDisposition Disposition = EBlackboardDisposition::Pending;
	ConditionVM::EConditionResultKind ResultKind = ConditionVM::EConditionResultKind::Bool;
	std::uint32_t ResultBits = 0;
	ConditionVM::FConditionEvalDiagnostic Diagnostic;
};
struct FRuntimeBlackboardReply
{
	ERuntimeBlackboardCommand Kind = ERuntimeBlackboardCommand::ReadCounters;
	EBlackboardDisposition Disposition = EBlackboardDisposition::Unsupported;
	std::uint64_t Tick = 0;
	FAgentLogicalKey Subject;
	FRuntimeBoardKey Board;
	FRuntimeBoardRevision Revision;
	FRuntimeBlackboardEvaluation Evaluation;
	FRuntimeBlackboardCounters Counters;
	std::span<const FRuntimeBoardFieldValue> Values;
};
struct FRuntimeBlackboardBoard
{
	FRuntimeBoardKey Key;
	Blackboard::EBlackboardKind Kind = Blackboard::EBlackboardKind::Agent;
	FRuntimeBoardRevision Revision;
	std::uint32_t FirstField = 0, FieldCount = 0;
};
// Values and evaluations are copied committed data. No mutable Blackboard view escapes the owner.
struct FRuntimeBlackboardFrame
{
	std::uint64_t Tick = 0, Epoch = 0;
	FRuntimeBlackboardCounters Counters;
	std::span<const FRuntimeBlackboardBoard> Boards;
	std::span<const FRuntimeBoardFieldValue> Values;
	std::span<const FRuntimeBlackboardEvaluation> Evaluations;
};
} // namespace Nexus::AIRuntime
