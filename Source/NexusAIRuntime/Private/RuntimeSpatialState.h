#pragma once

#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "AIRuntime/RuntimeSpatialReplay.h"
#include "RuntimeSpatialSourceCatalogState.h"
#include "RuntimeSpatialQueryState.h"
#include "AITransport/OwnedMessageLane.h"
#include "AIRuntime/RuntimeStage.h"
#include "AITransport/EndpointRegistry.h"
#include "Spatial/SpatialCoverWork.h"
#include "Spatial/SpatialTerrainPublicationPool.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
struct FInstanceState;
[[nodiscard]] bool ValidSpatialProvider(const FProviderDescriptor& Descriptor, std::uint32_t QueueSlots, std::uint32_t Credits, bool bLarge = false) noexcept;
[[nodiscard]] FProviderLedgerConfig EffectiveSpatialProviderConfig(const FRuntimeSpatialConfig& Config) noexcept;
inline constexpr std::uint32_t NoSpatialSlot = UINT32_MAX;
struct FRuntimeSpatialTile
{
	Spatial::FSpatialCoverWork Work;
	Spatial::FSpatialCoverLease Cover;
	Spatial::FSpatialTerrainLease Terrain;
	FSpatialSourceLease WorkSource;
	RuntimeSupport::FBuffer<Spatial::FSpatialTerrainSample> Samples;
	Spatial::FSpatialTerrainGrid Grid;
	Spatial::FSpatialRevision TerrainSource;
	FSpatialTileObservation Observation;
	FProviderPeerKey Owner;
	std::uint32_t SampleCount = 0;
	bool bUsed = false;
	bool bInFlight = false;
};
struct FRuntimeSpatialLink
{
	FProviderDescriptor Descriptor;
	FProviderBinding Binding;
	AITransport::FProducerPort Outbound;
	AITransport::FOwnedMessageProducer LargeOutbound;
	AITransport::FOwnedMessageLaneDescription LargeDescription;
	bool bLarge = false;
	std::uint32_t QueueSlots = 0;
	bool bUsed = false;
	bool bActive = false;
	bool bClosed = false;
};
struct FRuntimeSpatialCredit
{
	FProviderWireKey Key;
	FProviderPeerKey Peer;
	Spatial::FSpatialRevision Revision;
	Spatial::FSpatialCoverWorkToken WorkToken;
	Spatial::FSpatialQueryWorkTicket QueryToken;
	FSpatialSourceLease Source;
	FSpatialExposureCatalogLease Exposure;
	ESpatialProviderWork Kind = ESpatialProviderWork::CoverProjection;
	bool bQuery = false;
	FProviderTicket Ticket;
	FProviderDataLease Context;
	std::uint64_t Capability = 0;
	std::uint64_t TileIncarnation = 0;
	std::uint32_t Link = NoSpatialSlot;
	std::uint32_t Tile = NoSpatialSlot;
	std::uint32_t Elements = 0;
	bool bUsed = false;
	bool bTicket = false;
	bool bTombstone = false;
	bool bHeld = false;
};
struct FRuntimeSpatialPin
{
	FProviderPeerKey Source;
	Spatial::FSpatialTileKey Tile;
	std::uint64_t Incarnation = 0;
	std::uint64_t Ordinal = 0;
	std::uint32_t Query = UINT32_MAX;
	Spatial::FSpatialCoverLease Cover;
	Spatial::FSpatialTerrainLease Terrain;
	[[nodiscard]] std::span<const std::byte> Bytes() const noexcept { return Cover ? Cover->GetBytes() : Terrain ? Terrain->GetBytes() : std::span<const std::byte>{}; }
};
struct FRuntimeSpatialReply
{
	FSpatialCommandReply Value;
	std::uint64_t Pin = 0;
	std::array<std::byte, SpatialMaxChunkBytes> Chunk{};
};
struct FRuntimeSpatialState
{
	~FRuntimeSpatialState() noexcept;
	enum class EMode : std::uint8_t { Manual, Recording, Replay };
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config, std::uint64_t ProviderSeed) noexcept;
	[[nodiscard]] bool HasExternalReferences() const noexcept;
	void CaptureCatalog(std::uint64_t Tick) noexcept;
	void Stop(std::uint64_t Tick) noexcept;
	void ClosePeer(FProviderPeerKey Peer, std::uint64_t Tick) noexcept;
	[[nodiscard]] bool IsManaged() const noexcept { return Mode != EMode::Manual; }
	[[nodiscard]] FSpatialServiceResult Register(FInstanceState& State, FSpatialTileDefinition Definition, FProviderPeerKey Owner, FSpatialTileHandle& Out) noexcept;
	[[nodiscard]] FSpatialServiceResult Request(std::uint32_t Tile, const Spatial::FSpatialRevision& Revision, FSpatialRequestProviders Providers, std::uint64_t Tick) noexcept;
	void Retire(std::uint32_t Tile, std::uint64_t Tick) noexcept;
	[[nodiscard]] FSpatialServiceResult QueueTerrain(std::uint32_t Tile, const Spatial::FSpatialRevision& Revision, const Spatial::FSpatialTerrainGrid& Grid,
		std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept;
	[[nodiscard]] std::uint32_t Find(FSpatialTileHandle Handle, const FInstanceState& State) const noexcept;
	[[nodiscard]] std::uint32_t Find(Spatial::FSpatialTileKey Key, std::uint64_t Incarnation, FProviderPeerKey Owner) const noexcept;
	[[nodiscard]] std::uint32_t FindProvider(std::uint64_t Id) const noexcept;
	[[nodiscard]] FSpatialServiceResult Activate(std::uint32_t Link, bool bActive, bool bReplace, std::uint64_t Tick) noexcept;
	[[nodiscard]] FSpatialServiceResult Admit(FProviderPeerKey Peer, const FSpatialCommandView& Command, std::uint64_t Tick, bool bAck) noexcept;
	void CancelTile(std::uint32_t Tile, std::uint64_t Tick) noexcept;
	void Consume(std::uint64_t Tick) noexcept;
	void Advance(std::uint64_t Tick) noexcept;
	void AdmitCovers(std::uint64_t Tick) noexcept;
	[[nodiscard]] bool Dispatch(std::uint32_t Tile, std::uint32_t Link, std::uint64_t Capability, std::uint32_t Budget, std::uint64_t Tick, std::uint32_t& OutElements) noexcept;
	void DispatchWork(std::uint64_t Tick) noexcept;
	[[nodiscard]] bool DispatchQuery(std::uint32_t Link, std::uint8_t Lane, std::uint64_t Tick) noexcept;
	[[nodiscard]] bool PublishLarge(std::uint32_t Link, FSpatialLargeProviderRequest& Body, const FSpatialSourceLease& Source,
		FRuntimeSpatialCredit& Credit, std::uint64_t Tick) noexcept;
	[[nodiscard]] FSpatialServiceResult AdmitQuery(FProviderPeerKey Peer, const FSpatialQueryCommandView& Command, std::uint64_t Tick, bool bAck) noexcept;
	void ConsumeQuery(FRuntimeSpatialCredit& Credit, const FProviderResult& Result, std::uint64_t Tick) noexcept;
	void ProcessQueryCommand(FInstanceState& State, FStageContext& Context, std::size_t Index) noexcept;
	[[nodiscard]] ERuntimeStatus CompleteQueryCommands(FInstanceState& State, FStageContext& Context) noexcept;
	void ReleasePin(FRuntimeSpatialPin& Pin, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FInstanceState& State, FStageContext& Context) noexcept;
	[[nodiscard]] FSpatialServiceResult Pin(std::uint32_t Tile, const FSpatialCommandView& Command, FProviderPeerKey Source, FSpatialPublicationPin& Out) noexcept;
	[[nodiscard]] FRuntimeSpatialPin* FindPin(FProviderPeerKey Source, std::uint64_t Ordinal) noexcept;
	void CountFrame(std::uint64_t Tick) noexcept;

	FRuntimeSpatialConfig Config;
	RuntimeSupport::TShared<FSpatialSourceCatalogState> Catalog;
	Spatial::FSpatialCoverPublicationPool CoverPool;
	Spatial::FSpatialTerrainPublicationPool TerrainPool;
	FProviderLedger Ledger;
	RuntimeSupport::TUnique<FRuntimeSpatialQueryState> Queries;
	RuntimeSupport::FBuffer<FRuntimeSpatialTile> Tiles;
	RuntimeSupport::FBuffer<FRuntimeSpatialLink> Links;
	RuntimeSupport::FBuffer<FRuntimeSpatialCredit> Credits;
	RuntimeSupport::FBuffer<FRuntimeSpatialPin> Pins;
	RuntimeSupport::FBuffer<FRuntimeSpatialReply> Replies;
	RuntimeSupport::FBuffer<FSpatialSourceVisibility> Visibility;
	RuntimeSupport::FBuffer<FSpatialDispatchRecord> Dispatches;
	RuntimeSupport::FBuffer<std::byte> DispatchBytes;
	RuntimeSupport::FBuffer<FSpatialDispatchRecord> ExpectedDispatches;
	RuntimeSupport::FBuffer<std::byte> ExpectedBytes;
	RuntimeSupport::FBuffer<std::uint32_t> DispatchOffsets;
	RuntimeSupport::FBuffer<std::uint32_t> ExpectedOffsets;
	std::uint32_t DispatchBytesUsed = 0;
	std::uint32_t ExpectedBytesUsed = 0;
	std::array<Spatial::FSpatialCoverMaterial, Spatial::FSpatialCoverLimits::MaxMaterials> Materials{};
	FSpatialCommandScratch Scratch;
	std::array<std::byte, 4096> WireBytes{};
	std::array<std::byte, SpatialQueryMaxResultBytes> ResultBytes{};
	std::array<Spatial::FSpatialRayHit, SpatialMaxRaysPerDispatch> HitScratch{};
	FSpatialReplaySetup Setup;
	FSpatialServiceFrame Frame;
	FSpatialServiceDiagnostics Diagnostics;
	std::uint64_t NextPin = 1;
	std::uint32_t VisiblePrefix = 0;
	std::uint32_t VisibilityCount = 0;
	std::uint32_t ReplayVisibility = 0;
	std::uint32_t DispatchCount = 0;
	std::uint32_t ExpectedCount = 0;
	std::uint32_t CoverCursor = 0;
	std::uint32_t TerrainCursor = 0;
	std::uint32_t ProjectionCursor = 0;
	std::uint32_t RayCursor = 0;
	std::uint32_t DispatchLinkCursor = 0;
	std::array<std::uint8_t, 8> NextLane{};
	EMode Mode = EMode::Manual;
	bool bStopped = false;
	bool bDispatchMismatch = false;
};
class FSpatialAdapterStage final : public IRuntimeStage
{
public:
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
}
