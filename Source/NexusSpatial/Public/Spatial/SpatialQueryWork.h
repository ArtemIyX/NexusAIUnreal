#pragma once

#include "Spatial/SpatialQueryServiceRequest.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialQueryServiceBudget.h"
#include "Spatial/SpatialProjection.h"
#include "Spatial/SpatialRayBatch.h"
#include "Spatial/SpatialRayHit.h"
#include "Spatial/SpatialReachabilityRequest.h"
#include "Spatial/SpatialQueryResult.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <limits>

namespace Nexus::Spatial
{
class FSpatialQueryWorkState;
class FSpatialQueryDiagnosticsPublicationPool;
class FSpatialQueryTicket
{
public:
	[[nodiscard]] bool IsValid() const noexcept { return Issuer != 0 && Epoch != 0 && Generation != 0; }
	[[nodiscard]] bool operator==(const FSpatialQueryTicket&) const noexcept = default;
private:
	friend class FSpatialQueryWorkState;
	std::uint64_t Issuer = 0, Epoch = 0, Generation = 0;
	std::uint32_t Slot = 0;
};
class FSpatialQueryWorkTicket
{
public:
	[[nodiscard]] bool IsValid() const noexcept { return Issuer != 0 && Epoch != 0 && Generation != 0; }
	[[nodiscard]] bool operator==(const FSpatialQueryWorkTicket&) const noexcept = default;
private:
	friend class FSpatialQueryWorkState;
	std::uint64_t Issuer = 0, Epoch = 0, Generation = 0;
	std::uint32_t Slot = 0;
};
struct FSpatialQuerySourceKey
{
	std::uint64_t Id = 0, Generation = 0, Connection = 0;
	[[nodiscard]] bool operator==(const FSpatialQuerySourceKey&) const noexcept = default;
};
struct FSpatialQueryProviderTags
{
	std::uint64_t Projection = 0, Navigation = 0, Rays = 0;
};
struct FSpatialQueryPreparedRequest
{
	FSpatialQueryServiceRequest Request;
	FSpatialQueryProviderTags Providers;
	FSpatialQuerySourceKey Source;
	std::uint64_t ExpiryTick = (std::numeric_limits<std::uint64_t>::max)();
	std::uint64_t ExposurePublicationId = 0;
	bool bProjectOrigin = true;
	double OriginProjectionDistance = 1.0;
};
struct FSpatialQueryWorkConfig
{
	std::uint32_t MaxQueries = 16, MaxTileRevisions = 16, MaxDispatches = 16, MaxQueriesPerSource = 4;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
};
struct FSpatialQueryWorkPreparation
{
	std::size_t ReservedBytes = 0, AllocationCount = 0;
};
struct FSpatialQueryWorkBudget
{
	std::size_t Admissions = 4, NavigationSearches = 2, DispatchRays = 64, ProjectionRequests = 16;
};
enum class ESpatialQueryWorkKind : std::uint8_t { OriginProjection, CandidateProjection, Reachability, Rays };
enum class ESpatialQueryWorkPhase : std::uint8_t { Queued, OriginProjection, Generate, CandidateProjection, Navigation, Rays, Terminal };
struct FSpatialQueryProjectionWork
{
	FSpatialQueryWorkTicket Ticket;
	ESpatialQueryWorkKind Kind = ESpatialQueryWorkKind::OriginProjection;
	std::uint64_t ProviderTag = 0, ExpiryTick = 0;
	FSpatialRevision Revision;
	FSpatialProjection Projection;
};
struct FSpatialQueryNavigationWork
{
	FSpatialQueryWorkTicket Ticket;
	std::uint64_t ProviderTag = 0, ExpiryTick = 0;
	FSpatialRevision Revision;
	FSpatialReachabilityRequest Query;
	std::uint64_t ExposurePublicationId = 0;
};
struct FSpatialQueryRayWork
{
	FSpatialQueryWorkTicket Ticket;
	std::uint64_t ProviderTag = 0, ExpiryTick = 0;
	FSpatialRevision Revision;
	FSpatialRayBatch Batch;
};
struct FSpatialQueryWorkObservation
{
	ESpatialQueryWorkPhase Phase = ESpatialQueryWorkPhase::Queued;
	ESpatialStatus Status = ESpatialStatus::Pending;
	FSpatialQueryStats Stats;
	bool bIsAdmitted = false, bWaiting = false;
};
// One serialized owner. Work views expire on the next mutator; copy owned dispatch bytes before Commit.
class NEXUSSPATIAL_API FSpatialQueryWork
{
public:
	FSpatialQueryWork() noexcept;
	~FSpatialQueryWork();
	FSpatialQueryWork(const FSpatialQueryWork&) = delete;
	FSpatialQueryWork& operator=(const FSpatialQueryWork&) = delete;
	[[nodiscard]] static ESpatialStatus Measure(const FSpatialQueryWorkConfig&, FSpatialQueryWorkPreparation&) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialQueryWorkConfig&) noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;
	[[nodiscard]] ESpatialStatus CanSubmitPrepared(std::uint64_t OwnerTick, const FSpatialQueryPreparedRequest&) const noexcept;
	[[nodiscard]] ESpatialStatus SubmitPrepared(std::uint64_t OwnerTick, const FSpatialQueryPreparedRequest&, FSpatialQueryTicket& Out) noexcept;
	[[nodiscard]] ESpatialStatus SubmitPrepared(std::uint64_t OwnerTick, const FSpatialQueryPreparedRequest&,
		FSpatialQueryDiagnosticsPublicationPool&, FSpatialQueryTicket& Out) noexcept;
	[[nodiscard]] ESpatialStatus CanSetTileRevision(const FSpatialTileKey&, const FSpatialRevision*) const noexcept;
	[[nodiscard]] ESpatialStatus SetTileRevision(const FSpatialTileKey&, const FSpatialRevision*) noexcept;
	[[nodiscard]] ESpatialStatus PlanTick(std::uint64_t OwnerTick, const FSpatialQueryWorkBudget&) noexcept;
	[[nodiscard]] ESpatialStatus TakeProjectionWork(std::uint64_t ProviderTag, FSpatialQueryProjectionWork& Out) noexcept;
	[[nodiscard]] ESpatialStatus TakeNavigationWork(std::uint64_t ProviderTag, FSpatialQueryNavigationWork& Out) noexcept;
	[[nodiscard]] ESpatialStatus TakeRayWork(std::uint64_t ProviderTag, std::size_t MaxRays, FSpatialQueryRayWork& Out) noexcept;
	[[nodiscard]] ESpatialStatus CommitDispatch(FSpatialQueryWorkTicket) noexcept;
	[[nodiscard]] ESpatialStatus AbortDispatch(FSpatialQueryWorkTicket) noexcept;
	[[nodiscard]] bool IsDispatchPending(FSpatialQueryWorkTicket) const noexcept;
	[[nodiscard]] bool HasReadyWork(std::uint64_t ProviderTag, ESpatialQueryWorkKind Kind) const noexcept;
	[[nodiscard]] ESpatialStatus ApplyProjection(std::uint64_t OwnerTick, FSpatialQueryWorkTicket,
		ESpatialStatus, const FSpatialNavLocation&) noexcept;
	[[nodiscard]] ESpatialStatus ApplyNavigation(std::uint64_t OwnerTick, FSpatialQueryWorkTicket,
		ESpatialStatus, std::span<const FSpatialPathResult>) noexcept;
	[[nodiscard]] ESpatialStatus ApplyRays(std::uint64_t OwnerTick, FSpatialQueryWorkTicket,
		ESpatialStatus, std::span<const FSpatialRayHit>) noexcept;
	[[nodiscard]] ESpatialStatus RequestCancel(std::uint64_t OwnerTick, FSpatialQueryTicket) noexcept;
	[[nodiscard]] ESpatialStatus Poll(FSpatialQueryTicket, FSpatialQueryResult& Out) noexcept;
	[[nodiscard]] ESpatialStatus Observe(FSpatialQueryTicket, FSpatialQueryWorkObservation& Out) const noexcept;
	[[nodiscard]] ESpatialStatus DetachAll(std::uint64_t OwnerTick, ESpatialStatus Reason = ESpatialStatus::Cancelled) noexcept;
	[[nodiscard]] bool IsDrained() const noexcept;
	[[nodiscard]] FSpatialQueryServiceStats GetTickStats() const noexcept;
private:
	RuntimeSupport::TUnique<FSpatialQueryWorkState> State;
};
}
