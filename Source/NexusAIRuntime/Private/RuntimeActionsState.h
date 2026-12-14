#pragma once
#include "AIRuntime/RuntimeActions.h"
#include "AIRuntime/RuntimeStage.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::AIRuntime
{
class FRuntimeHfsmProgramCatalogState;
class FRuntimeConditionBundleCatalogState;
struct FRuntimeActionsData;
class FRuntimeActionsState final
{
public:
	FRuntimeActionsState() noexcept;
	~FRuntimeActionsState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeActionsConfig&, std::size_t&) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeActionsConfig&, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
		const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>&,
		const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>&, FRuntimeActionsSeeds = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext&) noexcept;
	void BeginShutdown() noexcept;
	[[nodiscard]] ERuntimeStatus Shutdown(std::uint64_t Tick) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	void OnAgentRemoved(FAgentLogicalKey, std::uint64_t Tick) noexcept;
	void SetVisiblePrefix(std::uint32_t) noexcept;
	[[nodiscard]] FRuntimeActionsSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeActionsSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	[[nodiscard]] ERuntimeStatus CopyIntentionJournal(std::span<FRuntimeActionIntention>, std::size_t& OutCount) const noexcept;
private:
	friend struct FRuntimeActionsData;
	RuntimeSupport::TUnique<FRuntimeActionsData> Data;
	[[nodiscard]] ERuntimeStatus PreflightSubject(FStageContext&, FAgentRegistration, FAgentLogicalKey&, std::uint32_t&) const noexcept;
	void CommitSubject(FStageContext&, std::uint32_t, FAgentRegistration, FAgentLogicalKey&) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateSubject(FStageContext&, FAgentLogicalKey) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveSubject(FStageContext&, FAgentLogicalKey) noexcept;
	[[nodiscard]] bool IsSourceConnected(FStageContext&, FAgentSourceKey) const noexcept;
	[[nodiscard]] EActionDisposition ResolveConditions(FStageContext&, ConditionVM::FConditionBundleKey, ConditionVM::FConditionBundleLease&) const noexcept;
	[[nodiscard]] EBlackboardDisposition ValidateGuard(FStageContext&, FAgentSourceKey, FRuntimeBoardKey, FRuntimeBoardKey,
		const ConditionVM::FConditionBundleLease&, std::uint64_t Program, std::uint64_t ExpectedEpoch, std::uint64_t& OutEpoch) const noexcept;
	[[nodiscard]] EBlackboardDisposition EvaluateGuard(FStageContext&, FAgentSourceKey, FRuntimeBoardKey, FRuntimeBoardKey,
		const ConditionVM::FConditionBundleLease&, std::uint64_t Program, std::uint32_t Events, std::uint64_t ExpectedEpoch,
		FRuntimeBlackboardEvaluation&) const noexcept;
};
}
