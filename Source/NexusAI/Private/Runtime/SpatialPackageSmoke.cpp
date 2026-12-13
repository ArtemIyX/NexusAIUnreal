#include "Runtime/SpatialPackageSmoke.h"

#include "Spatial/SpatialCoverPeek.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace Nexus::AIRuntime
{
void PumpSpatialPackageSmoke(const RuntimeSupport::TShared<FSpatialClientSession>& Client,
	Spatial::FSpatialUnrealClientHandle NativeClient, FSpatialRequestProviders CoverProviders,
	FSpatialQueryProviders QueryProviders, std::uint64_t RuntimeTick) noexcept
{
#if !UE_BUILD_SHIPPING
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("NexusAISpatialSmoke"));
	if (!bEnabled || !Client || !NativeClient.IsValid()) { return; }
	using namespace Spatial;
	struct FSmokeState
	{
		FSpatialUnrealClientHandle Native;
		FSpatialRevision Revision;
		FSpatialClientTileToken Tile;
		FSpatialClientQueryToken Query;
		FSpatialClientArtifactLease Cover;
		FSpatialClientArtifactLease Result;
		FSpatialCoverKey Anchor;
		std::uint64_t DefinitionRevision = 0;
		std::uint64_t FirstTick = 0;
		bool bSubmitted = false;
		bool bObserved = false;
		bool bFinished = false;
	};
	static FSmokeState State;
	if (State.bFinished) { return; }
	if (!State.Native.IsValid()) { State.Native = NativeClient; }
	if (State.Native != NativeClient) { return; }
	if (!State.Tile.Generation)
	{
		FSpatialUnrealSourceAddress Address;
		if (FindSpatialUnrealSource(NativeClient, FVector(-120.0, 110.0, 30.0), Address) != ESpatialStatus::Ready) { return; }
		FSpatialSourceKey Published;
		if (PublishSpatialUnrealSource(NativeClient, Address.Revision, Published) != ESpatialStatus::Ready) { return; }
		const auto Registered = Client->TryRegisterTile({Address.Revision, CoverProviders}, State.Tile);
		if (Registered.Status != ESpatialClientStatus::Queued) { return; }
		State.Revision = Address.Revision;
		UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PACKAGED_SMOKE_SOURCE world=%llu tile=%llu navigation=%llu collision=%llu publication=%llu"),
			State.Revision.Key.World, State.Revision.Key.Tile, State.Revision.Navigation, State.Revision.Collision, State.Revision.Tile);
	}
	if (!State.Cover)
	{
		static_cast<void>(Client->TryReadPublication(State.Tile, ESpatialPublication::Cover));
		if (Client->AcquireOwnedPublication(State.Tile, ESpatialPublication::Cover, State.Cover).Status != ESpatialClientStatus::Ready) { return; }
	}
	if (!State.bSubmitted)
	{
		FSpatialCoverArtifactView Cover;
		if (!State.Cover->GetCoverView(Cover) || Cover.Revision != State.Revision || Cover.Points.empty()) { return; }
		const FSpatialCoverPoint* Anchor = nullptr;
		for (const auto& Point : Cover.Points)
		{
			if (Point.Peeks == static_cast<std::uint8_t>(ESpatialCoverPeek::Over)
				&& Point.CoveredDirections && Point.Obstacle && Point.Location.Polygon)
			{
				Anchor = &Point;
				break;
			}
		}
		if (!Anchor) { return; }
		std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Excluded{};
		std::size_t Count = 0;
		for (const auto& Point : Cover.Points)
		{
			if (Point.Key != Anchor->Key) { Excluded[Count++] = Point.Key; }
		}
		FSpatialRuntimeQueryRequest Request;
		Request.Revision = State.Revision;
		Request.Providers = QueryProviders;
		Request.Definition.Id = 1901;
		Request.Definition.ResultLimit = 1;
		Request.Origin = Anchor->Location;
		Request.Target = {Anchor->Location.Position.X - Anchor->WalkableNormal.X * 3.0,
			Anchor->Location.Position.Y - Anchor->WalkableNormal.Y * 3.0, Anchor->Location.Position.Z + 0.65};
		Request.Excluded = std::span{Excluded}.first(Count);
		Request.bCollectDiagnostics = true;
		FSpatialQueryDefinitionValue Definition;
		if (FSpatialQueryDefinitionCodec::Cook(Request.Definition, Definition) != ESpatialStatus::Ready) { return; }
		if (Client->TrySubmitQuery(State.Tile, Request, State.Query).Status != ESpatialClientStatus::Queued) { return; }
		State.Anchor = Anchor->Key;
		State.DefinitionRevision = Definition.Revision;
		State.bSubmitted = true;
	}
	static_cast<void>(Client->TryReadQuery(State.Query));
	if (!State.Result && Client->AcquireOwnedResult(State.Query, State.Result).Status != ESpatialClientStatus::Ready) { return; }
	FSpatialQueryArtifactView Result;
	if (!State.Result->GetQueryView(Result) || Result.Revision != State.Revision || Result.DefinitionId != 1901
		|| Result.DefinitionRevision != State.DefinitionRevision || Result.Rows.size() != 1
		|| Result.Rows.front().Key.Source != ESpatialQuerySource::Cover || Result.Rows.front().Key.Point != State.Anchor
		|| !Result.Rows.front().Location.Polygon || Result.Stats.NavQualified == 0 || Result.Stats.RaysSubmitted == 0) { return; }
	if (!State.bObserved)
	{
		State.FirstTick = RuntimeTick;
		State.bObserved = true;
		return;
	}
	if (RuntimeTick <= State.FirstTick) { return; }
	State.bFinished = true;
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PACKAGED_SMOKE_SUCCESS definition=1901 definition_revision=%llu world=%llu tile=%llu navigation=%llu collision=%llu publication=%llu polygon=%llu first_tick=%llu later_tick=%llu rows=%llu"),
		State.DefinitionRevision, State.Revision.Key.World, State.Revision.Key.Tile, State.Revision.Navigation,
		State.Revision.Collision, State.Revision.Tile, Result.Rows.front().Location.Polygon, State.FirstTick, RuntimeTick,
		static_cast<std::uint64_t>(Result.Rows.size()));
	FPlatformMisc::RequestExit(false);
#endif
}
}
