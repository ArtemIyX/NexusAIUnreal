#pragma once
#include "AIRuntime/RuntimePlanningProgram.h"
#include "AIRuntime/RuntimeBlackboard.h"
#include "Goap/Data/Enums/GoapStatus.h"
#include "Goap/Data/Structs/GoapCondition.h"
#include "Htn/Data/Structs/HtnTaskRef.h"
#include "Htn/Data/Enums/HtnStatus.h"
#include <array>
namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t PlanningStageId = 10;
inline constexpr std::size_t PlanningCommandBytes = 4096, PlanningReplyBytes = 2048, PlanningMaxFrameBytes = 65536, PlanningMaxSteps = 64;
struct FRuntimePlanningConfig
{
	bool bGoapEnabled = false, bHtnEnabled = false;
	std::uint32_t MaxSources = 4, MaxGoals = 32, MaxGoalsPerSource = 8, MaxPendingJobs = 32, MaxPlanSteps = 64;
	std::uint32_t AttemptsPerTick = 4, AttemptsPerSource = 1;
	std::uint32_t GoapNodes = 256, GoapMaxDepth = 8;
	std::uint64_t GoapMaxCost = UINT64_MAX;
	std::uint32_t HtnMaxOperations = 256, HtnMaxDepth = 16, HtnAgendaNodes = 128, HtnChoices = 128, HtnTraceEntries = 128;
	std::uint32_t MaxOutputBytes = 65536;
	std::size_t MaxReservedBytes = 8 * 1024 * 1024;
	bool operator==(const FRuntimePlanningConfig&) const = default;
};
struct FRuntimePlanningSeeds
{
	std::uint64_t NextGoal = 1, NextPlan = 1;
	bool operator==(const FRuntimePlanningSeeds&) const = default;
};
struct FRuntimePlanningGoalKey
{
	// Id belongs to the caller; Incarnation belongs to the runtime.
	FAgentLogicalKey Subject;
	std::uint64_t Id = 0, Incarnation = 0;
	bool operator==(const FRuntimePlanningGoalKey&) const = default;
};
struct FRuntimePlanningPlanKey
{
	FRuntimePlanningGoalKey Goal;
	std::uint64_t Generation = 0;
	bool operator==(const FRuntimePlanningPlanKey&) const = default;
};
struct FRuntimePlanningBoardStamp
{
	EPlanningBoardRole Role = EPlanningBoardRole::Agent;
	FRuntimeBoardKey Key;
	FRuntimeBoardRevision Revision;
	bool operator==(const FRuntimePlanningBoardStamp&) const = default;
};
struct FRuntimePlanningFactSnapshot
{
	std::uint64_t TrueBits = 0, ValidBits = 0, BindingMask = 0, CaptureTick = 0, Epoch = 0;
	std::array<FRuntimePlanningBoardStamp, 2> Boards{};
	std::uint8_t BoardCount = 0;
	bool operator==(const FRuntimePlanningFactSnapshot&) const = default;
};
enum class EPlanningDisposition : std::uint8_t
{
	Ready, Pending, Found, AlreadySatisfied, NoPlan, BudgetExceeded, FactsUnavailable, Cancelled, Invalidated, Busy,
	DuplicateSubject, DuplicateGoal, UnknownProgram, StaleSubject, StaleGoal, StalePlan, Forbidden, InvalidValue, InvalidGoal,
	InvalidBinding, StaleRevision, Capacity, IdentityExhausted, Closed, Unsupported
};
enum class EPlanningInvalidation : std::uint8_t { None, SelectedFacts, StaleBoard, BindingChanged, GoalChanged, SubjectRemoved, SourceClosed, Cancelled, Shutdown };
enum class ERuntimePlanningCommand : std::uint8_t { RegisterSubject, RemoveSubject, SetGoal, ReplaceGoal, RemoveGoal, Plan, CancelPlan, ReadPlan, ReadCounters };
struct FRuntimePlanningStep
{
	std::uint32_t Action = 0, Primitive = UINT32_MAX, Payload = 0;
	bool operator==(const FRuntimePlanningStep&) const = default;
};
struct FRuntimePlanningPlanValue
{
	FRuntimePlanningPlanKey Key;
	FRuntimePlanningProgramKey Program;
	EPlanningProgramKind Kind = EPlanningProgramKind::Goap;
	EPlanningDisposition Disposition = EPlanningDisposition::Ready;
	EPlanningInvalidation Invalidation = EPlanningInvalidation::None;
	GOAP::EGoapStatus GoapStatus = GOAP::EGoapStatus::InvalidRequest;
	HTN::EHtnStatus HtnStatus = HTN::EHtnStatus::InvalidRequest;
	FRuntimePlanningFactSnapshot Facts;
	std::uint64_t RelevantMask = 0, TotalCost = 0, CompletedTick = 0;
	std::uint32_t StepCount = 0;
	std::array<FRuntimePlanningStep, PlanningMaxSteps> Steps{};
	bool operator==(const FRuntimePlanningPlanValue&) const = default;
};
struct FRuntimePlanningCommand
{
	ERuntimePlanningCommand Kind = ERuntimePlanningCommand::ReadCounters;
	FAgentLogicalKey Subject;
	FRuntimePlanningGoalKey Goal;
	FRuntimePlanningPlanKey Plan;
	FRuntimePlanningProgramKey Program;
	FRuntimeBoardKey AgentBoard, SquadBoard;
	GOAP::FGoapCondition GoapGoal;
	HTN::FHtnTaskRef HtnRoot;
	// Plan checks ExpectedEpoch at search admission; explicit ValidBits are intersected with AllowedFacts.
	std::uint64_t ExpectedEpoch = 0, TrueBits = 0, ValidBits = UINT64_MAX;
};
struct FRuntimePlanningCounters
{
	std::uint64_t Accepted = 0, Attempts = 0, Found = 0, NoPlan = 0, BudgetExceeded = 0, Cancelled = 0, Invalidated = 0, Deferred = 0;
	bool operator==(const FRuntimePlanningCounters&) const = default;
};
struct FRuntimePlanningReply
{
	ERuntimePlanningCommand Kind = ERuntimePlanningCommand::ReadCounters;
	EPlanningDisposition Disposition = EPlanningDisposition::Ready;
	std::uint64_t Tick = 0;
	FAgentLogicalKey Subject;
	FRuntimePlanningGoalKey Goal;
	FRuntimePlanningPlanValue Value;
	FRuntimePlanningCounters Counters;
};
struct FRuntimePlanningFrame
{
	std::uint64_t Tick = 0;
	FRuntimePlanningCounters Counters;
	std::span<const FRuntimePlanningPlanValue> Plans;
};
}
