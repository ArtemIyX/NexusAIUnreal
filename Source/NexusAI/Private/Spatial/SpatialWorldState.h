#pragma once

#include "SpatialWorldTile.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/SpatialQueryService.h"
#include "Spatial/SpatialTileHandle.h"
#if WITH_EDITOR
#include "Spatial/SpatialEditorPreviewTileLease.h"
#endif

class UNexusSpatialWorldSubsystem;

namespace Nexus::Spatial
{
class FSpatialWorldState final : public INavQuery, public IPhysicsQuery
{
public:
	explicit FSpatialWorldState(const UNexusSpatialWorldSubsystem& InHost) noexcept : Host(InHost) {}
	static constexpr std::size_t MaxTiles = 16;
	static constexpr std::size_t AdmissionsPerTick = 2;

	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override;
	ESpatialStatus Project(const FSpatialRevision& Revision,
		const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override;
	ESpatialStatus TestReachability(const FSpatialRevision& Revision,
		const FSpatialReachabilityRequest& Request, std::span<FSpatialPathResult> Results) noexcept override;
	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override;
	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override;
	void RequestCancel(FSpatialTicket Ticket) noexcept override;

	RuntimeSupport::TShared<INavQuery> Navigation;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Physics;
	std::array<FSpatialWorldTile, MaxTiles> Tiles;
	RuntimeSupport::TUnique<FSpatialQueryService> Queries;
#if WITH_EDITOR
	std::array<FSpatialQueryServiceTicket, FSpatialQueryServiceLimits::MaxSlots> DiscardedQueries;
	static constexpr std::size_t MaxPreviewHolders = MaxTiles * 2;
	std::array<FSpatialEditorPreviewTileLease, MaxPreviewHolders> PreviewHolders;
	std::array<FSpatialTileHandle, MaxTiles> DiscardedPreviewTiles;
#endif
	std::size_t AdmissionCursor = 0;
	std::uint64_t QueryGeneration = 0;
	bool bIsDraining = false;

private:
	const UNexusSpatialWorldSubsystem& Host;
};
}
