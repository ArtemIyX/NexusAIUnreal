#pragma once
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "AIRuntime/RuntimeStage.h"
#include "AITransport/OwnedMessageLane.h"
namespace Nexus::AIRuntime
{
class FRuntimeFoliageCatalogState;
struct FRuntimeVisionData;
// Parent owns the catalog anchor and destroys this child first. All operations are execution-owner serialized.
struct FRuntimeVisionState
{
	FRuntimeVisionState() noexcept;
	~FRuntimeVisionState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeVisionConfig&, std::uint32_t LocalSceneSlots,
												std::uint64_t& OutBytes) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeVisionConfig&, std::uint64_t Instance, std::uint64_t Epoch, std::uint32_t RateN,
										 std::uint32_t RateD, const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& CatalogOrNull,
										 FRuntimeVisionSeeds Seeds = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus Shutdown(std::uint64_t Tick) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	[[nodiscard]] FRuntimeVisionSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeVisionSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	void SetSceneVisibility(std::uint32_t CapturedPrefix) noexcept;
	[[nodiscard]] ERuntimeStatus AttachProvider(FProviderDescriptor, FProviderDataLease, AITransport::FOwnedMessageProducer&&,
												FVisionProviderHandle&) noexcept;
	[[nodiscard]] ERuntimeStatus AttachReplayProvider(const FVisionProviderSetup&, FProviderDataLease) noexcept;
	[[nodiscard]] std::uint64_t ReadDynamicReservedBytes() const noexcept;
	[[nodiscard]] ERuntimeStatus ActivateProvider(FVisionProviderHandle, bool bActive, bool bReplace, std::uint64_t Tick) noexcept;
	[[nodiscard]] std::uint32_t ProviderCount() const noexcept;
	[[nodiscard]] ERuntimeStatus ReadProviderSetup(std::uint32_t Index, FVisionProviderSetup&) const noexcept;
	[[nodiscard]] ERuntimeStatus BeginRecording() noexcept;
	[[nodiscard]] ERuntimeStatus PrepareReplayDispatches(std::span<const FVisionReplayDispatch>) noexcept;
	[[nodiscard]] std::uint32_t DispatchCount() const noexcept;
	[[nodiscard]] ERuntimeStatus ReadDispatch(std::uint32_t Index, FVisionDispatchRecord&, std::span<const std::byte>&) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyDispatch(std::uint32_t Index, std::span<std::byte>, FVisionDispatchRecord&) const noexcept;
	[[nodiscard]] bool DispatchReplayComplete() const noexcept;
	RuntimeSupport::TUnique<FRuntimeVisionData> Data;
};
} // namespace Nexus::AIRuntime
