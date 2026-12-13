#pragma once

#include "Spatial/SpatialUnrealProviderClient.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include <array>

class ARecastNavMesh;

namespace Nexus::Spatial::UnrealClient
{
inline constexpr std::size_t ClientSlots = 32, WorkSlots = 8, SourceSlots = 64, ExposureSlots = 8;
inline constexpr std::size_t ExposureBudget = 512 * 1024;
inline constexpr std::uint32_t RequestSchema = static_cast<std::uint32_t>(AIRuntime::ESpatialQueryWireSchema::ProviderRequest);
inline constexpr std::uint32_t ResultSchema = static_cast<std::uint32_t>(AIRuntime::ESpatialQueryWireSchema::ProviderResult);
enum class EWorkPhase : std::uint8_t { Free, Owned, AwaitAck, Native, NativePending, Result, AwaitResult };
struct FWork
{
	AITransport::FOwnedMessage Message;
	AIRuntime::FProviderWireKey Key;
	FSpatialRevision Revision;
	std::uint64_t Capability = 0, Expiry = 0, Epoch = 0, Sequence = 0;
	EWorkPhase Phase = EWorkPhase::Free;
	FSpatialTicket NativeTicket;
	AITransport::FRequestTicket Ticket;
	AIRuntime::EProviderStatus Outcome = AIRuntime::EProviderStatus::Ready;
	std::array<std::byte, AIRuntime::SpatialQueryMaxResultBytes> Result{};
	std::size_t ResultBytes = 0;
	AITransport::FSnapshotLease Snapshot;
};
struct FLink
{
	FSpatialUnrealProviderLinkPorts Ports;
	std::array<FWork, WorkSlots> Work;
	AITransport::FSnapshotStore Results;
	AIRuntime::FSpatialLargeProviderScratch Scratch;
	std::array<FSpatialPathResult, AIRuntime::SpatialQueryMaxDestinations> Paths;
	std::array<FSpatialRayHit, AIRuntime::SpatialQueryMaxDispatchRays> Hits;
	std::uint64_t Epoch = 1, NextSequence = 1, SnapshotRevision = 1, ControlSequence = 0;
	AITransport::FRequestTicket ControlTicket;
	bool bDirty = true, bWantActive = false, bReplace = false, bControlPending = false, bSentActive = false;
	bool bProtocolFailed = false;
	std::uint32_t Cursor = 0;
};
struct FSource
{
	FSpatialUnrealSourceAddress Address;
	FSpatialNavLease Nav;
	ESpatialUnrealSourceAuthority Authority = ESpatialUnrealSourceAuthority::Recast;
	std::uint64_t NavigationEpoch = 0;
	TWeakObjectPtr<ARecastNavMesh> Mesh;
	const void* Native = nullptr;
};
struct FExposure
{
	AIRuntime::FSpatialExposureKey Key;
	FSpatialExposureLease Raster;
	std::uint64_t Bytes = 0;
};
struct FState
{
	FState() noexcept {}
	FSpatialUnrealClientConfig Config;
	TWeakObjectPtr<UWorld> World;
	std::array<FLink, 2> Links;
	AIRuntime::FSpatialSourcePublisher Sources;
	AIRuntime::FSpatialExposurePublisher Exposures;
	RuntimeSupport::TShared<INavQuery> Navigation;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Physics;
	std::array<FSource, SourceSlots> Source;
	std::array<FExposure, ExposureSlots> Exposure;
	std::uint64_t Generation = 0, Tick = 0, NextStamp = 1, ExposureBytes = 0;
	std::uint64_t OwnedBytes = 0, LaneBytes = 0, FlowBytes = 0;
	std::uint32_t NativeDepth = 0, LinkCursor = 0;
	bool bClosing = false, bFinishing = false, bInPump = false, bRetiring = false;
	bool bNavDirty = true, bPhysicsDirty = true;
	ESpatialStatus NavStatus = ESpatialStatus::Unavailable, PhysicsStatus = ESpatialStatus::Unavailable;
};
extern std::array<RuntimeSupport::TShared<FState>, ClientSlots> Registry;
[[nodiscard]] RuntimeSupport::TShared<FState> Find(FSpatialUnrealClientHandle Handle) noexcept;
void EnsureDelegates() noexcept;
void ReleaseDelegatesIfEmpty() noexcept;
void RefreshNative(FState& State) noexcept;
void RetireNative(FState& State) noexcept;
void AfterNativeCall(FState& State) noexcept;
void PollPhysics(FState& State, FSpatialUnrealClientProgress& Progress) noexcept;
void RunNavigation(FState& State) noexcept;
void PumpTransport(FState& State, FSpatialUnrealClientProgress& Progress) noexcept;
void ResetWork(FState& State, FLink& Link, FWork& Work) noexcept;
[[nodiscard]] bool Decode(FLink& Link, FWork& Work, AIRuntime::FSpatialLargeProviderRequest& Out) noexcept;
[[nodiscard]] FSource* FindSource(FState& State, const FSpatialRevision& Revision) noexcept;
[[nodiscard]] ESpatialStatus ClassifySource(FState& State, const FSpatialRevision& Revision) noexcept;
[[nodiscard]] ESpatialStatus ExtractSource(FState& State, const FVector& Position, FSpatialUnrealSourceAddress& Out) noexcept;
[[nodiscard]] bool SourceCurrent(const FState& State, const FSource& Source) noexcept;
[[nodiscard]] AIRuntime::EProviderStatus ProviderStatus(ESpatialStatus Status) noexcept;
struct FNativeCall
{
	explicit FNativeCall(FState& InState) noexcept : State(InState) { ++State.NativeDepth; }
	~FNativeCall() noexcept { --State.NativeDepth; AfterNativeCall(State); }
	FState& State;
};
}
