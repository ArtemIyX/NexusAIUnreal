#pragma once
#include "AIRuntime/RuntimePlanning.h"
#include "AIRuntime/RuntimeStage.h"
namespace Nexus::AIRuntime
{
class FRuntimePlanningProgramCatalogState;
class FRuntimeConditionBundleCatalogState;
struct FRuntimePlanningData;
class FRuntimePlanningState
{
public:
	FRuntimePlanningState() noexcept;
	~FRuntimePlanningState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimePlanningConfig&, std::size_t&) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimePlanningConfig&, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
		const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>&, const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>&,
		FRuntimePlanningSeeds = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext&) noexcept;
	void OnAgentRemoved(FAgentLogicalKey, std::uint64_t Tick) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus Shutdown(std::uint64_t Tick) noexcept;
	void SetVisiblePrefix(std::uint32_t) noexcept;
	[[nodiscard]] FRuntimePlanningSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimePlanningSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlans(std::span<FRuntimePlanningPlanValue>, std::size_t& OutCount) const noexcept;
private:
	friend struct FRuntimePlanningData;
	[[nodiscard]] ERuntimeStatus PreflightSubject(FStageContext&, FAgentRegistration, FAgentLogicalKey&, std::uint32_t&) const noexcept;
	void CommitSubject(FStageContext&, std::uint32_t, FAgentRegistration, FAgentLogicalKey&) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateSubject(FStageContext&, FAgentLogicalKey) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveSubject(FStageContext&, FAgentLogicalKey) noexcept;
	[[nodiscard]] EPlanningDisposition ResolveConditions(FStageContext&, ConditionVM::FConditionBundleKey, ConditionVM::FConditionBundleLease&) const noexcept;
	[[nodiscard]] EBlackboardDisposition ValidateFactContext(FStageContext&, FAgentSourceKey, FRuntimeBoardKey, FRuntimeBoardKey,
		const ConditionVM::FConditionBundleLease&, std::span<const FRuntimePlanningFactBinding>) const noexcept;
	[[nodiscard]] EBlackboardDisposition CaptureFacts(FStageContext&, FAgentSourceKey, FRuntimeBoardKey, FRuntimeBoardKey,
		const ConditionVM::FConditionBundleLease&, std::span<const FRuntimePlanningFactBinding>, std::uint64_t ExpectedEpoch,
		FRuntimePlanningFactSnapshot&) const noexcept;
	RuntimeSupport::TUnique<FRuntimePlanningData> Data;
};
}
