#include "AIRuntime/RuntimeSpatial.h"
#include "RuntimeSpatialState.h"
#include "RuntimeInstanceState.h"
#include "RuntimeSpatialWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
FSpatialServiceResult Failure(Spatial::ESpatialStatus Detail, EProviderStatus Provider = EProviderStatus::Invalid) noexcept
{
	return {Detail == Spatial::ESpatialStatus::Capacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::SpatialFailure, Detail, Provider};
}
Spatial::FSpatialCoverSettings CoverSettings(const FRuntimeSpatialConfig& Config, std::span<const Spatial::FSpatialCoverMaterial> Materials) noexcept
{
	return {Config.CoverSpacing, Config.CoverStandOff, Config.CoverMergeDistance, Config.CoverCellSize, Materials};
}
}
FProviderLedgerConfig EffectiveSpatialProviderConfig(const FRuntimeSpatialConfig& Config) noexcept
{
	auto Result = Config.Providers;
	if (Config.Queries.bEnabled && Config.Queries.MaxQueries != 0) { Result.MaxResultBytes = (std::max)(Result.MaxResultBytes, static_cast<std::uint32_t>(SpatialQueryMaxResultBytes)); }
	return Result;
}
bool ValidSpatialProvider(const FProviderDescriptor& Descriptor, std::uint32_t QueueSlots, std::uint32_t Credits, bool bLarge) noexcept
{
	const auto Capabilities = Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection) | Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays)
		| (bLarge ? Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability) : 0);
	return QueueSlots >= Credits && Descriptor.Id != 0 && Descriptor.Mode == EProviderMode::ExternalAsync
		&& Descriptor.Units == EProviderUnits::Metres && Descriptor.Capabilities != 0 && (Descriptor.Capabilities & ~Capabilities) == 0
		&& Descriptor.Peer.Source != 0 && Descriptor.Peer.Generation != 0 && Descriptor.Peer.Connection != 0
		&& Descriptor.RequestSchema == (bLarge ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest) : static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest))
		&& Descriptor.ResultSchema == (bLarge ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult) : static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult))
		&& Descriptor.MaxInFlight != 0 && Descriptor.MaxInFlight <= Credits;
}
FRuntimeSpatialState::~FRuntimeSpatialState() noexcept
{
	Stop(Frame.Tick);
}
ERuntimeStatus FRuntimeSpatialState::Measure(const FRuntimeConfig& Runtime, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	if (!Runtime.Spatial.bEnabled) { Out = 0; return ERuntimeStatus::Ready; }
	const auto& Config = Runtime.Spatial;
	if (Runtime.MaxStageOutputBytes < SpatialFrameBytes || Config.MaxTiles == 0 || Config.MaxTiles > 64 || Config.MaxProviderLinks == 0 || Config.MaxProviderLinks > 8
		|| Config.LogicalCreditsPerLink == 0 || Config.LogicalCreditsPerLink > 4096 || Config.MaxPins > 256
		|| Config.MaxTerrainCells == 0 || Config.MaxTerrainCells > 4096 || Config.RaysPerDispatch == 0
		|| Config.RaysPerDispatch > SpatialMaxRaysPerDispatch || Config.MaterialCount > Config.Materials.size()
		|| Config.Providers.MaxBindings < Config.MaxProviderLinks || Config.Providers.MaxInputBytes < 1536
		|| Config.Providers.MaxResultBytes < 2338 || Config.Providers.MaxTicketsPerBinding < Config.LogicalCreditsPerLink)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	std::array<Spatial::FSpatialCoverMaterial, Spatial::FSpatialCoverLimits::MaxMaterials> Materials;
	for (std::size_t Index = 0; Index < Config.MaterialCount; ++Index) { Materials[Index] = {Config.Materials[Index].Material, Config.Materials[Index].Protection}; }
	Spatial::FSpatialCoverWorkPreparation Work;
	Spatial::FSpatialCoverPoolPreparation Cover;
	Spatial::FSpatialTerrainPoolPreparation Terrain;
	FSpatialSourceCatalogCapacity Sources;
	FProviderCapacity Providers;
	std::uint64_t QueryBytes = 0;
	const auto QueryReady = FRuntimeSpatialQueryState::Measure(Runtime, Budget, QueryBytes);
	if (QueryReady != ERuntimeStatus::Ready) { return QueryReady; }
	if (Spatial::FSpatialCoverWork::Measure(CoverSettings(Config, std::span{Materials}.first(Config.MaterialCount)), Work) != Spatial::ESpatialStatus::Ready
		|| Spatial::FSpatialCoverPublicationPool::Measure({Config.CoverPublicationSlots, static_cast<std::size_t>(Config.MaxReservedBytes)}, Cover) != Spatial::ESpatialStatus::Ready
		|| Spatial::FSpatialTerrainPublicationPool::Measure({Config.TerrainPublicationSlots, Config.MaxTerrainCells, static_cast<std::size_t>(Config.MaxReservedBytes)}, Terrain) != Spatial::ESpatialStatus::Ready
		|| FSpatialSourceCatalogState::Measure(Config.Sources, Sources) != ESpatialSourcePublicationStatus::Ready
		|| FProviderLedger::Measure(EffectiveSpatialProviderConfig(Config), Providers) != EProviderStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Limit = (std::min)({Budget, Config.MaxReservedBytes, static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max())});
	std::uint64_t Bytes = 0;
	const auto Add = [&](std::uint64_t Count, std::uint64_t Size) -> bool
	{
		if (Size != 0 && Count > (Limit - Bytes) / Size) { return false; }
		Bytes += Count * Size;
		return true;
	};
	const std::uint64_t Replies = std::uint64_t(Runtime.Admission.MaxStreams) * Runtime.Admission.MaxPendingPerStream;
	if (!Add(1, sizeof(FRuntimeSpatialState)) || !Add(Config.MaxTiles, sizeof(FRuntimeSpatialTile))
		|| !Add(Config.MaxTiles, Work.ReservedBytes - sizeof(Spatial::FSpatialCoverWork))
		|| !Add(std::uint64_t(Config.MaxTiles) * Config.MaxTerrainCells, sizeof(Spatial::FSpatialTerrainSample))
		|| !Add(Config.MaxProviderLinks, sizeof(FRuntimeSpatialLink))
		|| !Add(std::uint64_t(Config.MaxProviderLinks) * Config.LogicalCreditsPerLink, sizeof(FRuntimeSpatialCredit))
		|| !Add(Config.MaxPins, sizeof(FRuntimeSpatialPin)) || !Add(Replies, sizeof(FRuntimeSpatialReply))
		|| !Add(std::uint64_t(Config.Sources.MaxRevisions) + (QueryBytes != 0 ? Config.Queries.Exposures.MaxPublications : 0), sizeof(FSpatialSourceVisibility))
		|| !Add(Config.MaxDispatchTraceRecords, 2 * (sizeof(FSpatialDispatchRecord) + sizeof(std::uint32_t)))
		|| !Add(2, QueryBytes != 0 ? Config.Queries.DispatchTraceBytes : std::uint64_t(Config.MaxDispatchTraceRecords) * 4096)
		|| !Add(1, QueryBytes)
		|| !Add(1, Cover.ReservedBytes - sizeof(Spatial::FSpatialCoverPublicationPool))
		|| !Add(1, Terrain.ReservedBytes - sizeof(Spatial::FSpatialTerrainPublicationPool))
		|| !Add(1, Sources.ReservedBytes) || !Add(1, Providers.ReservedBytes)) { return ERuntimeStatus::CapacityExceeded; }
	Out = Bytes;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeSpatialState::Prepare(const FRuntimeConfig& Runtime, std::uint64_t ProviderSeed) noexcept
{
	Config = Runtime.Spatial;
	const bool QueriesEnabled = Config.Queries.bEnabled && Config.Queries.MaxQueries != 0;
	const auto TraceBytes = QueriesEnabled ? std::size_t(Config.Queries.DispatchTraceBytes) : std::size_t(Config.MaxDispatchTraceRecords) * 4096;
	for (std::size_t Index = 0; Index < Config.MaterialCount; ++Index) { Materials[Index] = {Config.Materials[Index].Material, Config.Materials[Index].Protection}; }
	const auto Settings = CoverSettings(Config, std::span{Materials}.first(Config.MaterialCount));
	if (!Tiles.TryResize(Config.MaxTiles) || !Links.TryResize(Config.MaxProviderLinks)
		|| !Credits.TryResize(std::size_t(Config.MaxProviderLinks) * Config.LogicalCreditsPerLink)
		|| !Pins.TryResize(Config.MaxPins) || !Replies.TryResize(std::size_t(Runtime.Admission.MaxStreams) * Runtime.Admission.MaxPendingPerStream)
		|| !Visibility.TryResize(std::size_t(Config.Sources.MaxRevisions) + (QueriesEnabled ? Config.Queries.Exposures.MaxPublications : 0))
		|| !Dispatches.TryResize(Config.MaxDispatchTraceRecords) || !DispatchBytes.TryResize(TraceBytes)
		|| !ExpectedDispatches.TryResize(Config.MaxDispatchTraceRecords) || !ExpectedBytes.TryResize(TraceBytes)
		|| !DispatchOffsets.TryResize(Config.MaxDispatchTraceRecords) || !ExpectedOffsets.TryResize(Config.MaxDispatchTraceRecords))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	for (auto& Tile : Tiles)
	{
		if (!Tile.Samples.TryResize(Config.MaxTerrainCells)) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Tile.Work.Prepare(Settings);
		if (Ready != Spatial::ESpatialStatus::Ready) { return Ready == Spatial::ESpatialStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
	}
	const auto Cover = CoverPool.Prepare({Config.CoverPublicationSlots, static_cast<std::size_t>(Config.MaxReservedBytes)});
	const auto Terrain = TerrainPool.Prepare({Config.TerrainPublicationSlots, Config.MaxTerrainCells, static_cast<std::size_t>(Config.MaxReservedBytes)});
	const auto Source = FSpatialSourceCatalogState::Prepare(Config.Sources, Catalog);
	const auto Provider = Ledger.Prepare(EffectiveSpatialProviderConfig(Config), ProviderSeed);
	if (Cover != Spatial::ESpatialStatus::Ready || Terrain != Spatial::ESpatialStatus::Ready || Source != ESpatialSourcePublicationStatus::Ready || Provider != EProviderStatus::Ready)
	{
		return Cover == Spatial::ESpatialStatus::AllocationFailure || Terrain == Spatial::ESpatialStatus::AllocationFailure
			|| Source == ESpatialSourcePublicationStatus::AllocationFailure || Provider == EProviderStatus::AllocationFailure
			? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration;
	}
	if (QueriesEnabled)
	{
		Queries = RuntimeSupport::TryMakeUnique<FRuntimeSpatialQueryState>();
		if (!Queries) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Queries->Prepare(Runtime); if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	Setup.Config = Runtime;
	Setup.InitialProviderIncarnation = ProviderSeed;
	return ERuntimeStatus::Ready;
}
bool FRuntimeSpatialState::HasExternalReferences() const noexcept
{
	return !Catalog.IsUnique() || CoverPool.HasNonUniqueAnchors() || TerrainPool.HasNonUniqueAnchors() || (Queries && Queries->HasExternalReferences());
}
std::uint32_t FRuntimeSpatialState::Find(FSpatialTileHandle Handle, const FInstanceState& State) const noexcept
{
	if (Handle.Instance != State.OwnerIdentity || Handle.Epoch != State.DirectoryEpoch || Handle.Slot >= Tiles.size()) { return NoSpatialSlot; }
	const auto& Tile = Tiles[Handle.Slot];
	return Tile.bUsed && Tile.Observation.Incarnation == Handle.Generation ? Handle.Slot : NoSpatialSlot;
}
std::uint32_t FRuntimeSpatialState::Find(Spatial::FSpatialTileKey Key, std::uint64_t Incarnation, FProviderPeerKey Owner) const noexcept
{
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index)
	{
		const auto& Tile = Tiles[Index];
		if (Tile.bUsed && Tile.Observation.Key == Key && Tile.Observation.Incarnation == Incarnation && Tile.Owner == Owner) { return Index; }
	}
	return NoSpatialSlot;
}
std::uint32_t FRuntimeSpatialState::FindProvider(std::uint64_t Id) const noexcept
{
	for (std::uint32_t Index = 0; Index < Links.size(); ++Index) { if (Links[Index].bUsed && Links[Index].Descriptor.Id == Id) { return Index; } }
	return NoSpatialSlot;
}
FSpatialServiceResult FRuntimeSpatialState::Register(FInstanceState& State, FSpatialTileDefinition Definition, FProviderPeerKey Owner, FSpatialTileHandle& Out) noexcept
{
	const auto Projection = FindProvider(Definition.Providers.ProjectionProvider), Rays = FindProvider(Definition.Providers.SolidRayProvider);
	if (!Definition.InitialRevision.IsValid()
		|| (Definition.Providers.ProjectionProvider != 0 && (Projection == NoSpatialSlot
			|| (Links[Projection].Descriptor.Capabilities & Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection)) == 0))
		|| (Definition.Providers.SolidRayProvider != 0 && (Rays == NoSpatialSlot
			|| (Links[Rays].Descriptor.Capabilities & Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays)) == 0)))
	{
		return Failure(Spatial::ESpatialStatus::InvalidInput);
	}
	std::uint32_t Free = NoSpatialSlot;
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index)
	{
		if (Tiles[Index].bUsed && Tiles[Index].Observation.Key == Definition.InitialRevision.Key) { return Failure(Spatial::ESpatialStatus::InvalidInput); }
		if (!Tiles[Index].bUsed && Free == NoSpatialSlot) { Free = Index; }
	}
	if (Free == NoSpatialSlot) { return Failure(Spatial::ESpatialStatus::Capacity, EProviderStatus::Full); }
	if (State.NextSpatialTileIncarnation == UINT64_MAX) { return {ERuntimeStatus::GenerationExhausted}; }
	if (Queries)
	{
		const auto Ready = Queries->Work.CanSetTileRevision(Definition.InitialRevision.Key, &Definition.InitialRevision);
		if (Ready != Spatial::ESpatialStatus::Ready) { return Failure(Ready); }
		static_cast<void>(Queries->Work.SetTileRevision(Definition.InitialRevision.Key, &Definition.InitialRevision));
	}
	auto& Tile = Tiles[Free];
	Tile.Observation = {};
	Tile.bUsed = true;
	Tile.Owner = Owner;
	Tile.Observation.Key = Definition.InitialRevision.Key;
	Tile.Observation.Incarnation = State.NextSpatialTileIncarnation++;
	Tile.Observation.Requested = Definition.InitialRevision;
	Tile.Observation.Providers = Definition.Providers;
	Tile.Observation.CoverStatus = Spatial::ESpatialStatus::Pending;
	Tile.Observation.bCoverQueued = true;
	FSpatialTileHandle Handle;
	Handle.Instance = State.OwnerIdentity; Handle.Epoch = State.DirectoryEpoch; Handle.Slot = Free; Handle.Generation = Tile.Observation.Incarnation;
	Out = Handle;
	return {ERuntimeStatus::Ready, Spatial::ESpatialStatus::Pending};
}
FSpatialServiceResult FRuntimeSpatialState::Request(std::uint32_t Index, const Spatial::FSpatialRevision& Revision, FSpatialRequestProviders Providers, std::uint64_t Tick) noexcept
{
	auto& Tile = Tiles[Index];
	const auto Projection = FindProvider(Providers.ProjectionProvider), Rays = FindProvider(Providers.SolidRayProvider);
	if (!Revision.IsValid() || Revision.Key != Tile.Observation.Key || !Revision.CanFollow(Tile.Observation.Requested)
		|| (Providers.ProjectionProvider != 0 && (Projection == NoSpatialSlot
			|| (Links[Projection].Descriptor.Capabilities & Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection)) == 0))
		|| (Providers.SolidRayProvider != 0 && (Rays == NoSpatialSlot
			|| (Links[Rays].Descriptor.Capabilities & Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays)) == 0)))
	{
		return Failure(Spatial::ESpatialStatus::InvalidInput);
	}
	if (Queries)
	{
		const auto Ready = Queries->Work.CanSetTileRevision(Revision.Key, &Revision);
		if (Ready != Spatial::ESpatialStatus::Ready) { return Failure(Ready); }
		static_cast<void>(Queries->Work.SetTileRevision(Revision.Key, &Revision));
	}
	CancelTile(Index, Tick);
	Tile.Observation.Requested = Revision;
	Tile.Observation.Providers = Providers;
	Tile.Observation.CoverStatus = Spatial::ESpatialStatus::Pending;
	Tile.Observation.bCoverQueued = true;
	if (Tile.Observation.bTerrainQueued && Tile.TerrainSource != Revision) { Tile.Observation.bTerrainQueued = false; Tile.SampleCount = 0; }
	return {ERuntimeStatus::Ready, Spatial::ESpatialStatus::Pending};
}
void FRuntimeSpatialState::Retire(std::uint32_t Index, std::uint64_t Tick) noexcept
{
	auto& Tile = Tiles[Index];
	if (Queries) { static_cast<void>(Queries->Work.SetTileRevision(Tile.Observation.Key, nullptr)); }
	CancelTile(Index, Tick);
	for (auto& Pin : Pins) { if (Pin.Ordinal != 0 && Pin.Tile == Tile.Observation.Key && Pin.Incarnation == Tile.Observation.Incarnation) { Pin = {}; } }
	Tile.Cover.reset(); Tile.Terrain.reset(); Tile.WorkSource = {};
	Tile.Observation = {}; Tile.Owner = {}; Tile.SampleCount = 0; Tile.bUsed = false;
}
FSpatialServiceResult FRuntimeSpatialState::QueueTerrain(std::uint32_t Index, const Spatial::FSpatialRevision& Revision,
	const Spatial::FSpatialTerrainGrid& Grid, std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept
{
	auto& Tile = Tiles[Index];
	FSpatialCommandView Validation;
	Validation.Kind = ESpatialCommand::QueueTerrain; Validation.Tile = Tile.Observation.Key; Validation.Incarnation = Tile.Observation.Incarnation;
	Validation.Revision = Revision; Validation.Grid = Grid; Validation.Samples = Samples;
	if (!SpatialWire::Valid(Validation) || Samples.size() > Config.MaxTerrainCells) { return Failure(Spatial::ESpatialStatus::InvalidInput); }
	if (Revision != Tile.Observation.Requested) { return Failure(Spatial::ESpatialStatus::StaleRevision, EProviderStatus::StaleRevision); }
	if (Tile.Observation.bTerrainQueued) { return Failure(Spatial::ESpatialStatus::Capacity, EProviderStatus::Full); }
	std::copy(Samples.begin(), Samples.end(), Tile.Samples.begin());
	Tile.Grid = Grid; Tile.SampleCount = static_cast<std::uint32_t>(Samples.size()); Tile.TerrainSource = Revision;
	Tile.Observation.bTerrainQueued = true; Tile.Observation.TerrainStatus = Spatial::ESpatialStatus::Pending;
	return {ERuntimeStatus::Ready, Spatial::ESpatialStatus::Pending};
}
void FRuntimeSpatialState::CaptureCatalog(std::uint64_t Tick) noexcept
{
	if (Mode == EMode::Replay)
	{
		while (ReplayVisibility < VisibilityCount && Visibility[ReplayVisibility].Tick <= Tick)
		{
			const auto& Value = Visibility[ReplayVisibility++]; VisiblePrefix = Value.PublishedPrefix;
			if (Queries) { Queries->VisibleExposurePrefix = Value.PublishedExposurePrefix; }
		}
		return;
	}
	const auto Published = Catalog->PublishedCount();
	const auto Exposures = Queries ? Queries->Exposures->PublishedCount() : 0;
	const bool Changed = Published != VisiblePrefix || (Queries && Exposures != Queries->VisibleExposurePrefix);
	if (Changed && Mode == EMode::Recording && VisibilityCount < Visibility.size()) { Visibility[VisibilityCount++] = {Tick, Published, Exposures}; }
	VisiblePrefix = Published; if (Queries) { Queries->VisibleExposurePrefix = Exposures; }
}
void FRuntimeSpatialState::AdmitCovers(std::uint64_t Tick) noexcept
{
	std::uint32_t Admitted = 0;
	for (std::uint32_t Attempt = 0; Attempt < Tiles.size() && Admitted < Config.CoverAdmissionsPerStep; ++Attempt)
	{
		const auto Index = CoverCursor;
		CoverCursor = (CoverCursor + 1) % static_cast<std::uint32_t>(Tiles.size());
		auto& Tile = Tiles[Index];
		if (!Tile.bUsed || !Tile.Observation.bCoverQueued || Tile.Work.IsBusy()) { continue; }
		FSpatialSourceLease Source;
		if (Catalog->Find({Tile.Observation.Requested}, VisiblePrefix, Source) != ESpatialSourcePublicationStatus::Ready)
		{
			Tile.Observation.CoverStatus = Spatial::ESpatialStatus::Unavailable;
			Tile.Observation.bCoverQueued = false;
			continue;
		}
		++Diagnostics.CoverBeginCalls;
		const auto Begun = Tile.Work.Begin(CoverPool, Tile.Observation.Requested, Source.GetNav()->GetBoundaries());
		Tile.Observation.CoverStatus = Begun;
		if (Begun == Spatial::ESpatialStatus::Capacity) { continue; }
		Tile.Observation.bCoverQueued = false;
		if (Begun != Spatial::ESpatialStatus::Pending && Begun != Spatial::ESpatialStatus::Ready && Begun != Spatial::ESpatialStatus::Empty) { continue; }
		Tile.WorkSource = Source;
		Tile.Observation.bCoverBusy = Tile.Work.IsBusy();
		++Admitted;
		++Frame.CoverAdmissions;
	}
	static_cast<void>(Tick);
}
void FRuntimeSpatialState::Advance(std::uint64_t Tick) noexcept
{
	for (auto& Tile : Tiles)
	{
		if (!Tile.bUsed) { continue; }
		const bool bBusy = Tile.Work.IsBusy();
		if (!bBusy && (Tile.Work.ReadPhase() != Spatial::ESpatialCoverWorkPhase::Terminal || !Tile.WorkSource)) { continue; }
		if (bBusy) { ++Diagnostics.CoverAdvanceCalls; }
		if (Tile.Work.ReadPhase() == Spatial::ESpatialCoverWorkPhase::Complete)
		{
			Spatial::FSpatialCoverLease Candidate;
			const auto Finished = Tile.Work.Finish(Tile.Observation.Requested, Candidate);
			Tile.Observation.CoverStatus = Finished;
			if (Finished == Spatial::ESpatialStatus::Ready || Finished == Spatial::ESpatialStatus::Empty)
			{
				Tile.Cover = std::move(Candidate);
				Tile.Observation.CoverRevision = Tile.Cover->GetRevision();
				++Frame.CoverPublications;
				Tile.WorkSource = {};
			}
		}
		else if (Tile.Work.ReadPhase() == Spatial::ESpatialCoverWorkPhase::Terminal)
		{
			Tile.Observation.CoverStatus = Tile.Work.ReadStatus();
			Tile.Work.Cancel(); Tile.WorkSource = {};
			Tile.bInFlight = false;
		}
		Tile.Observation.bCoverBusy = Tile.Work.IsBusy();
	}
	std::uint32_t Built = 0;
	for (std::uint32_t Attempt = 0; Attempt < Tiles.size() && Built < Config.TerrainBuildsPerStep; ++Attempt)
	{
		const auto Index = TerrainCursor;
		TerrainCursor = (TerrainCursor + 1) % static_cast<std::uint32_t>(Tiles.size());
		auto& Tile = Tiles[Index];
		if (!Tile.bUsed || !Tile.Observation.bTerrainQueued) { continue; }
		Spatial::FSpatialTerrainLease Candidate;
		const auto Status = TerrainPool.Build(Tile.TerrainSource, Tile.Grid, std::span{Tile.Samples.data(), Tile.SampleCount}, Candidate);
		Tile.Observation.TerrainStatus = Status;
		if (Status == Spatial::ESpatialStatus::Capacity) { continue; }
		Tile.Observation.bTerrainQueued = false;
		++Built; ++Frame.TerrainBuilds;
		if (Status == Spatial::ESpatialStatus::Ready)
		{
			if (Tile.Terrain && Tile.Terrain->GetSource() == Candidate->GetSource())
			{
				if (!std::ranges::equal(Tile.Terrain->GetBytes(), Candidate->GetBytes())) { Tile.Observation.TerrainStatus = Spatial::ESpatialStatus::InvalidInput; continue; }
			}
			else
			{
				Tile.Terrain = std::move(Candidate);
				Tile.Observation.TerrainRevision = Tile.Terrain->GetSource();
				++Frame.TerrainPublications;
			}
		}
	}
	for (auto& Tile : Tiles) { if (Tile.bUsed) { Tile.Observation.Tick = Tick; } }
}
void FRuntimeSpatialState::Stop(std::uint64_t Tick) noexcept
{
	if (bStopped) { return; }
	if (Catalog) { Catalog->Close(); }
	if (Queries) { Queries->Stop(Tick); }
	if (Mode == EMode::Replay && DispatchCount != ExpectedCount) { bDispatchMismatch = true; ++Frame.DispatchFailures; }
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index) { if (Tiles[Index].bUsed) { Retire(Index, Tick); } }
	Ledger.Stop();
	for (auto& Credit : Credits)
	{
		if (Credit.bTicket) { FProviderResult Result; static_cast<void>(Ledger.Poll(Credit.Ticket, ResultBytes, Result)); }
		Credit = {};
	}
	for (auto& Pin : Pins) { Pin = {}; }
	for (auto& Link : Links) { Link.Outbound = {}; Link.LargeOutbound = {}; Link.bActive = false; Link.bClosed = true; }
	bStopped = true;
}
void FRuntimeSpatialState::CountFrame(std::uint64_t Tick) noexcept
{
	Frame.Tick = Tick;
	for (const auto& Tile : Tiles) { Frame.Tiles += Tile.bUsed ? 1 : 0; }
	for (const auto& Credit : Credits)
	{
		Frame.Credits += Credit.bUsed && Credit.bHeld ? 1 : 0; Frame.Tombstones += Credit.bUsed && Credit.bTombstone ? 1 : 0;
	}
}
}
