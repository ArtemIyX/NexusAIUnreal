#pragma once

#include "Spatial/SpatialEditorPreviewController.h"
#include "Spatial/SpatialUnrealProviderClient.h"

class ANexusSpatialQueryPreview;

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Spatial::Editor::Tests
{
enum class ESpatialEditorPreviewFault : std::uint32_t
{
	None = 0, StatePreparation = 1, NativePreparation = 2, PumpRegistration = 4
};
struct FSpatialEditorPreviewResources
{
	std::uint64_t States = 0, Pumps = 0, NativeClients = 0;
	bool operator==(const FSpatialEditorPreviewResources&) const = default;
};
struct NEXUSAIEDITOR_API FSpatialEditorPreviewTestAccess
{
	static void SetFailures(std::uint32_t Mask) noexcept;
	[[nodiscard]] static FSpatialEditorPreviewResources ReadResources() noexcept;
	[[nodiscard]] static RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> GetHost(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> GetClient(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> GetHost(const ANexusSpatialQueryPreview& Actor) noexcept;
	[[nodiscard]] static FSpatialUnrealClientHandle GetNativeClient(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static AIRuntime::FSpatialClientTileToken GetTile(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static AIRuntime::FSpatialClientQueryToken GetQuery(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static FSpatialRevision GetRevision(const FSpatialEditorPreviewController& Controller) noexcept;
	[[nodiscard]] static FSpatialEditorPreviewController& GetController(ANexusSpatialQueryPreview& Actor) noexcept;
	[[nodiscard]] static std::uint64_t ReadEpoch(const FSpatialEditorPreviewController& Controller) noexcept;
};
}
#endif
