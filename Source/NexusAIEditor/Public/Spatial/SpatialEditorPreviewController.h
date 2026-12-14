#pragma once

#include "Runtime/UnrealRuntimeHost.h"
#include "Spatial/SpatialEditorPreviewSession.h"
#include "Spatial/SpatialCookedQuery.h"

class UWorld;

namespace Nexus::Spatial::Editor
{
struct FSpatialEditorPreviewState;
struct FSpatialEditorPreviewLifetime;
namespace Tests { struct FSpatialEditorPreviewTestAccess; }
struct FSpatialEditorPreviewConfig
{
	// Cover preparation completes several asynchronous provider round trips before query admission.
	static constexpr std::uint64_t DefaultLifetimeTicks = 7000;
	AIRuntime::EUnrealRuntimeHostMode Mode = AIRuntime::EUnrealRuntimeHostMode::AutomaticWorker;
	std::uint64_t LifetimeTicks = DefaultLifetimeTicks;
};
// External editor management, including destruction, is serialized on the game thread.
// The independent host captures only portable state; published artifacts have no editor lifetime.
class NEXUSAIEDITOR_API FSpatialEditorPreviewController final
{
public:
	FSpatialEditorPreviewController() noexcept = default;
	~FSpatialEditorPreviewController();
	FSpatialEditorPreviewController(const FSpatialEditorPreviewController&) = delete;
	FSpatialEditorPreviewController& operator=(const FSpatialEditorPreviewController&) = delete;
	[[nodiscard]] ESpatialStatus Begin(UWorld& World, const FSpatialCookedQueryLease& Definition,
		const AIRuntime::FSpatialRuntimeQueryRequest& Input, FSpatialEditorPreviewConfig Config = {});
	[[nodiscard]] ESpatialStatus BeginOverwatch(UWorld& World, const AIRuntime::FSpatialRuntimeQueryRequest& Input,
		FSpatialEditorPreviewConfig Config = {});
	[[nodiscard]] AIRuntime::FSpatialClientResult TryQueueTerrain(FSpatialTerrainGrid Grid, std::span<const FSpatialTerrainSample> Samples);
	[[nodiscard]] ESpatialStatus Pump();
	[[nodiscard]] ESpatialStatus Cancel();
	void Close();
	[[nodiscard]] AIRuntime::ERuntimeStatus AdvanceTicks(std::uint64_t Count, AIRuntime::FRuntimeAdvanceResult& Out);
	[[nodiscard]] AIRuntime::ERuntimeWorkerStatus ReadObservation(AIRuntime::FRuntimeWorkerObservation& Out) const;
	[[nodiscard]] bool IsPending() const;
	[[nodiscard]] ESpatialStatus GetStatus() const;
	[[nodiscard]] const FSpatialEditorPreviewSession& GetPreview() const;

private:
	friend struct Tests::FSpatialEditorPreviewTestAccess;
	[[nodiscard]] ESpatialStatus Start(UWorld& World, const AIRuntime::FSpatialRuntimeQueryRequest& Input,
		FSpatialEditorPreviewConfig Config);
	RuntimeSupport::TShared<FSpatialEditorPreviewState> State;
	RuntimeSupport::TShared<FSpatialEditorPreviewSession> Display;
	RuntimeSupport::TShared<FSpatialEditorPreviewLifetime> Lifetime;
	std::uint64_t ColdEpoch = 0;
};
}
