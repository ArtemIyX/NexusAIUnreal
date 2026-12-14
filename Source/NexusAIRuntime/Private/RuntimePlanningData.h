#pragma once
#include "RuntimePlanningState.h"
#include "RuntimePlanningProgramCodec.h"
#include "RuntimePlanningProgramCatalogState.h"
#include "RuntimeConditionBundleCatalogState.h"
#include "Goap/GoapWorkspace.h"
#include "Htn/HtnWorkspace.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>
namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t NoPlanningIndex = UINT32_MAX;
struct FRuntimePlanningSource
{
	FAgentSourceKey Key;
	std::uint32_t Attempts = 0, NextGoal = 0;
	bool bUsed = false;
};
struct FRuntimePlanningGoal
{
	FRuntimePlanningProgramLease Program;
	ConditionVM::FConditionBundleLease Conditions;
	FRuntimePlanningGoalKey Key;
	FRuntimeBoardKey Agent, Squad;
	GOAP::FGoapCondition GoapGoal;
	HTN::FHtnTaskRef HtnRoot;
	FRuntimePlanningPlanValue Current;
	std::uint64_t RelevantMask = 0;
	std::uint32_t Pending = NoPlanningIndex;
	bool bUsed = false, bHasCapture = false;
};
struct FRuntimePlanningJob
{
	FRuntimeRequestKey Request;
	FRuntimePlanningGoalKey Goal;
	FRuntimePlanningPlanKey Plan;
	std::uint64_t ExpectedEpoch = 0, TrueBits = 0, ValidBits = 0;
	FRuntimePlanningPlanValue Terminal;
	bool bUsed = false, bTerminal = false;
};
struct FRuntimePlanningData
{
	FRuntimePlanningData() noexcept {}
	FRuntimePlanningState* Owner = nullptr;
	FRuntimePlanningConfig Config;
	FRuntimePlanningSeeds Seeds;
	FRuntimePlanningProgramCatalogState* Programs = nullptr;
	FRuntimeConditionBundleCatalogState* Conditions = nullptr;
	GOAP::FGoapWorkspace Goap;
	HTN::FHtnWorkspace Htn;
	RuntimeSupport::FBuffer<FRuntimePlanningSource> Sources;
	RuntimeSupport::FBuffer<FRuntimePlanningGoal> Goals;
	RuntimeSupport::FBuffer<FRuntimePlanningJob> Jobs;
	RuntimeSupport::FBuffer<HTN::FHtnMethodTraceEntry> Trace;
	RuntimeSupport::FBuffer<FRuntimePlanningPlanValue> OutputPlans;
	RuntimeSupport::FBuffer<std::byte> Output;
	std::array<GOAP::FGoapActionId, PlanningMaxSteps> GoapSteps{};
	std::array<HTN::FHtnPlanStep, PlanningMaxSteps> HtnSteps{};
	std::array<std::byte, PlanningReplyBytes> ReplyBytes{};
	FRuntimePlanningCounters Counters;
	std::uint64_t Tick = 0;
	std::uint32_t VisiblePrefix = 0, Attempts = 0, NextSource = 0;
	bool bClosed = false, bPristine = true;
	[[nodiscard]] std::uint32_t Source(FAgentSourceKey, bool Create) noexcept;
	[[nodiscard]] std::uint32_t FindGoal(FRuntimePlanningGoalKey) const noexcept;
	[[nodiscard]] std::uint32_t FindGoalIdentity(FAgentLogicalKey, std::uint64_t) const noexcept;
	void Finish(std::uint32_t Job, const FRuntimePlanningPlanValue&) noexcept;
	void Invalidate(std::uint32_t Goal, EPlanningInvalidation, bool Remove) noexcept;
	void RemoveSubject(FAgentLogicalKey) noexcept;
	void Validate(FStageContext&) noexcept;
	void Search(FStageContext&, std::uint32_t Goal) noexcept;
	[[nodiscard]] ERuntimeStatus Flush(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus Reply(FStageContext&, FRuntimeRequestKey, const FRuntimePlanningReply&) noexcept;
	[[nodiscard]] FRuntimePlanningReply Command(FStageContext&, FAgentSourceKey, FRuntimeRequestKey, const FRuntimePlanningCommand&, bool& OutPending) noexcept;
};
}
