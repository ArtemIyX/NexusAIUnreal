#pragma once
#include "AIRuntime/RuntimeBlackboardBindings.h"
#include "AIRuntime/RuntimeStage.h"

namespace Nexus::AIRuntime
{
class FRuntimeConditionBundleCatalogState;
struct FRuntimeBlackboardData;
namespace Tests
{
struct FRuntimeBlackboardTestAccess;
}
// Serialized owner only. Prepare/destruction require quiescence; borrowed board data never leaves Execute.
class FRuntimeBlackboardState final
{
public:
	FRuntimeBlackboardState() noexcept;
	~FRuntimeBlackboardState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeBlackboardConfig&, std::size_t&) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeBlackboardConfig&, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
										 const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>&,
										 const FRuntimeBlackboardBindingsLease&, FRuntimeBlackboardSeeds = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus Shutdown(std::uint64_t Tick) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	void OnAgentRemoved(FAgentLogicalKey, std::uint64_t Tick) noexcept;
	void SetVisiblePrefix(std::uint32_t) noexcept;
	[[nodiscard]] FRuntimeBlackboardSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeBlackboardSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	[[nodiscard]] EBlackboardDisposition ResolveBoard(FAgentSourceKey, std::uint64_t AgentId, std::uint64_t BoardId,
													  Blackboard::EBlackboardKind, FRuntimeBoardKey& Out,
													  ConditionVM::FConditionBundleLease& OutBundle) const noexcept;
	[[nodiscard]] EBlackboardDisposition ApplyProjectionWrites(std::uint64_t Producer, FRuntimeBoardKey, ConditionVM::FConditionBundleKey,
															   std::span<const FRuntimeBoardFieldValue>) noexcept;
	[[nodiscard]] EBlackboardDisposition QueueDecisionWrites(FAgentSourceKey, FRuntimeBoardKey, ConditionVM::FConditionBundleKey,
															 std::span<const FRuntimeBoardFieldValue>) noexcept;
	[[nodiscard]] EBlackboardDisposition ReadBoardValues(FRuntimeBoardKey, std::span<FRuntimeBoardFieldValue>,
														 FRuntimeBoardRevision& OutRevision, std::size_t& OutCount) const noexcept;

private:
	friend struct FRuntimeBlackboardData;
	friend struct Tests::FRuntimeBlackboardTestAccess;
	RuntimeSupport::TUnique<FRuntimeBlackboardData> Data;
	[[nodiscard]] ERuntimeStatus PreflightSubject(FStageContext&, FAgentRegistration, FAgentLogicalKey&, std::uint32_t&) const noexcept;
	void CommitSubject(FStageContext&, std::uint32_t, FAgentRegistration, FAgentLogicalKey&) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateSubject(FStageContext&, FAgentLogicalKey) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveSubject(FStageContext&, FAgentLogicalKey) noexcept;
};
} // namespace Nexus::AIRuntime
