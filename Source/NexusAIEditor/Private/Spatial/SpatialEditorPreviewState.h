#pragma once

#include "Spatial/SpatialEditorPreviewController.h"
#include "Spatial/SpatialUnrealProviderClient.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Delegates/Delegate.h"
#include <atomic>

namespace Nexus::AIRuntime { class FUnrealRuntimeBootstrap; }
namespace Nexus::Spatial::Editor
{
struct FSpatialEditorPreviewLifetime
{
	std::uint64_t Epoch = 0;
	bool bAlive = true, bIsStarting = false;
};
struct FSpatialEditorPreviewState
{
	FSpatialEditorPreviewState() noexcept;
	~FSpatialEditorPreviewState();
	void Pump();
	void Close();
	void FinishClose();
	void RemoveRegistrations();
	void RequestViewportFrames() const;

	RuntimeSupport::TUnique<AIRuntime::FUnrealRuntimeBootstrap> Bootstrap;
	RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> Host;
	RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> Client;
	RuntimeSupport::TShared<FSpatialEditorPreviewSession> Display;
	TWeakObjectPtr<UWorld> World;
	FDelegateHandle PumpHandle, CleanupHandle;
	FSpatialUnrealClientHandle Native;
	FSpatialUnrealSourceAddress Address;
	AIRuntime::FSpatialClientTileToken Tile;
	AIRuntime::FSpatialRuntimeQueryRequest Query;
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Excluded{};
	std::array<FSpatialObservationSample, FSpatialOverwatchDefinition::MaxSamples> Samples{};
	FSpatialEditorPreviewConfig Config;
	std::uint64_t LastTick = 0, TerrainOperation = 0, TerrainAckTick = 0;
	ESpatialStatus Status = ESpatialStatus::Pending;
	bool bTrackSource = false, bQuerySubmitted = false, bTerrainAcknowledged = false;
	bool bPumping = false, bCloseRequested = false, bClosed = false;
};
namespace Tests
{
extern std::atomic_uint32_t PreviewFailures;
extern std::atomic_uint64_t PreviewStates, PreviewPumps, PreviewNativeClients;
}
}
