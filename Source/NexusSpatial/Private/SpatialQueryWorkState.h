#pragma once

#include "Spatial/SpatialQueryWork.h"
#include "Spatial/SpatialQueryServiceLimits.h"
#include "SpatialQueryJobData.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Spatial
{
class FSpatialQueryWorkState
{
public:
	struct FSlot
	{
		RuntimeSupport::TUnique<FSpatialQueryJobData> Data;
		FSpatialQueryPreparedRequest Input;
		FSpatialQueryResult Result;
		std::uint64_t Generation = 0, RetryAfter = 0;
		ESpatialQueryWorkPhase Phase = ESpatialQueryWorkPhase::Queued;
		ESpatialStatus Status = ESpatialStatus::Pending;
		bool bUsed = false, bAdmitted = false, bWaiting = false, bOwnNavigation = false;
	};
	struct FMember
	{
		FSpatialQueryTicket Ticket;
		std::array<std::uint16_t, FSpatialQueryLimits::MaxCandidates> Mapping{};
		std::size_t Count = 0;
	};
	enum class EGroupState : std::uint8_t { Free, Offered, InFlight };
	struct FGroup
	{
		std::array<FMember, FSpatialQueryServiceLimits::MaxSlots> Members{};
		std::array<FSpatialNavLocation, FSpatialLimits::MaxDestinations> Destinations{};
		std::array<FSpatialRay, FSpatialLimits::MaxRays> Rays{};
		FSpatialReachabilityRequest Query;
		FSpatialRevision Revision;
		FSpatialProjection Projection;
		std::uint64_t Generation = 0, ProviderTag = 0, ExposureId = 0;
		std::size_t MembersCount = 0, Count = 0;
		ESpatialQueryWorkKind Kind = ESpatialQueryWorkKind::OriginProjection;
		EGroupState State = EGroupState::Free;
	};
	[[nodiscard]] static ESpatialStatus Measure(const FSpatialQueryWorkConfig&, FSpatialQueryWorkPreparation&) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialQueryWorkConfig&) noexcept;
	[[nodiscard]] std::size_t StorageBytes() const noexcept;
	[[nodiscard]] bool HasQueries() const noexcept;
	[[nodiscard]] bool Drained() const noexcept;
	[[nodiscard]] ESpatialStatus CanSubmit(std::uint64_t, const FSpatialQueryPreparedRequest&) const noexcept;
	[[nodiscard]] ESpatialStatus Submit(std::uint64_t, const FSpatialQueryPreparedRequest&,
		FSpatialQueryDiagnosticsPublicationPool*, FSpatialQueryTicket&) noexcept;
	[[nodiscard]] ESpatialStatus CanSet(const FSpatialTileKey&, const FSpatialRevision*) const noexcept;
	[[nodiscard]] ESpatialStatus Set(const FSpatialTileKey&, const FSpatialRevision*) noexcept;
	[[nodiscard]] ESpatialStatus Plan(std::uint64_t, const FSpatialQueryWorkBudget&) noexcept;
	[[nodiscard]] ESpatialStatus TakeProjection(std::uint64_t, FSpatialQueryProjectionWork&) noexcept;
	[[nodiscard]] ESpatialStatus TakeNavigation(std::uint64_t, FSpatialQueryNavigationWork&) noexcept;
	[[nodiscard]] ESpatialStatus TakeRays(std::uint64_t, std::size_t, FSpatialQueryRayWork&) noexcept;
	[[nodiscard]] ESpatialStatus Commit(FSpatialQueryWorkTicket) noexcept;
	[[nodiscard]] ESpatialStatus Abort(FSpatialQueryWorkTicket) noexcept;
	[[nodiscard]] bool DispatchPending(FSpatialQueryWorkTicket) const noexcept;
	[[nodiscard]] bool ReadyWork(std::uint64_t, ESpatialQueryWorkKind) const noexcept;
	[[nodiscard]] ESpatialStatus ApplyProjection(std::uint64_t, FSpatialQueryWorkTicket, ESpatialStatus, const FSpatialNavLocation&) noexcept;
	[[nodiscard]] ESpatialStatus ApplyNavigation(std::uint64_t, FSpatialQueryWorkTicket, ESpatialStatus, std::span<const FSpatialPathResult>) noexcept;
	[[nodiscard]] ESpatialStatus ApplyRays(std::uint64_t, FSpatialQueryWorkTicket, ESpatialStatus, std::span<const FSpatialRayHit>) noexcept;
	[[nodiscard]] ESpatialStatus Cancel(std::uint64_t, FSpatialQueryTicket) noexcept;
	[[nodiscard]] ESpatialStatus Poll(FSpatialQueryTicket, FSpatialQueryResult&) noexcept;
	[[nodiscard]] ESpatialStatus Observe(FSpatialQueryTicket, FSpatialQueryWorkObservation&) const noexcept;
	[[nodiscard]] ESpatialStatus Detach(std::uint64_t, ESpatialStatus) noexcept;
	FSpatialQueryServiceStats Stats;

private:
	[[nodiscard]] FSpatialQueryTicket Ticket(std::size_t) const noexcept;
	[[nodiscard]] FSpatialQueryWorkTicket WorkTicket(std::size_t) const noexcept;
	[[nodiscard]] FSlot* Find(FSpatialQueryTicket) noexcept;
	[[nodiscard]] const FSlot* Find(FSpatialQueryTicket) const noexcept;
	[[nodiscard]] FGroup* Find(FSpatialQueryWorkTicket) noexcept;
	[[nodiscard]] const FGroup* Find(FSpatialQueryWorkTicket) const noexcept;
	[[nodiscard]] bool ValidTime(std::uint64_t Tick) const noexcept;
	void Owner(std::uint64_t Tick) noexcept;
	void Finish(FSlot&, ESpatialStatus) noexcept;
	void CleanupGroups() noexcept;
	void Clear(FGroup&) noexcept;
	void Order() noexcept;
	void Pump(FSlot&) noexcept;
	[[nodiscard]] std::uint64_t Expiry(const FGroup&) const noexcept;
	[[nodiscard]] std::size_t FreeGroup() const noexcept;
	[[nodiscard]] ESpatialStatus NewOffer(std::size_t, ESpatialQueryWorkKind, std::uint64_t) noexcept;
	[[nodiscard]] ESpatialStatus ValidateApply(std::uint64_t, FSpatialQueryWorkTicket, ESpatialQueryWorkKind, ESpatialStatus) const noexcept;
	[[nodiscard]] bool HasRevision(const FSpatialRevision&) const noexcept;
	RuntimeSupport::FBuffer<FSlot> Slots;
	RuntimeSupport::FBuffer<FGroup> Groups;
	std::array<FSpatialRevision, FSpatialQueryServiceLimits::MaxTileRevisions> Revisions{};
	std::array<std::size_t, FSpatialQueryServiceLimits::MaxSlots> Ordered{};
	FSpatialQueryWorkConfig Config;
	FSpatialQueryWorkBudget Remaining;
	std::uint64_t Issuer = 0, Epoch = 1, LastOwnerTick = 0, LastPlannedTick = 0;
	std::size_t OrderedCount = 0, Offered = static_cast<std::size_t>(-1);
	bool bHasOwner = false, bHasPlan = false, bStopped = false;
};
}
