#pragma once

#include "SpatialQueryServiceRayGroup.h"
#include "SpatialQueryServiceSlot.h"
#include "Spatial/SpatialQueryService.h"

namespace Nexus::Spatial
{
class FSpatialQueryServiceNavBatch;

class FSpatialQueryServiceState
{
public:
	FSpatialQueryServiceState(INavQuery& InNav, IPhysicsQuery& InPhysics) noexcept : Nav(InNav), Physics(InPhysics) {}
	[[nodiscard]] ESpatialStatus PrepareJobs() noexcept;
	[[nodiscard]] ESpatialStatus CanSetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept;
	[[nodiscard]] ESpatialStatus SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept;
	[[nodiscard]] ESpatialStatus CanSubmit(const FSpatialQueryServiceRequest& Request) const noexcept;
	[[nodiscard]] ESpatialStatus Submit(const FSpatialQueryServiceRequest& Request, FSpatialQueryServiceTicket& Out) noexcept;
	[[nodiscard]] ESpatialStatus RequestCancel(FSpatialQueryServiceTicket Ticket) noexcept;
	[[nodiscard]] ESpatialStatus Poll(FSpatialQueryServiceTicket Ticket, FSpatialQueryResult& Out) noexcept;
	[[nodiscard]] ESpatialStatus Tick(const FSpatialQueryServiceBudget& Budget) noexcept;
	[[nodiscard]] bool IsDrained() const noexcept;
	[[nodiscard]] bool CanUse(const INavQuery& InNav, const IPhysicsQuery& InPhysics) const noexcept;
	void BeginShutdown() noexcept;

	FSpatialQueryServiceStats Stats;

private:
	[[nodiscard]] bool HasRevision(const FSpatialRevision& Revision) const noexcept;
	[[nodiscard]] ESpatialStatus FindRevisionSlot(const FSpatialTileKey& Key, const FSpatialRevision* Current,
		std::size_t& Out) const noexcept;
	[[nodiscard]] ESpatialStatus FindSubmissionSlot(const FSpatialQueryServiceRequest& Request, std::size_t& Out) const noexcept;
	void Fence(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept;
	[[nodiscard]] FSpatialQueryServiceSlot* Find(FSpatialQueryServiceTicket Ticket) noexcept;
	void OrderActive() noexcept;
	void RetireObsolete() noexcept;
	void AdvanceRetained() noexcept;
	void Admit(std::size_t Count) noexcept;
	void SearchNavigation(std::size_t Count) noexcept;
	[[nodiscard]] ESpatialStatus RunNavigationBatch(const FSpatialRevision& Revision, const FSpatialQueryServiceNavBatch& Batch) noexcept;
	void StageRays(std::size_t Quota) noexcept;
	void PollGroups() noexcept;
	void DispatchGroups() noexcept;
	[[nodiscard]] FSpatialQueryServiceRayGroup* FindFreeGroup() noexcept;
	void GatherRayGroup(FSpatialQueryServiceRayGroup& Group, std::size_t Begin) noexcept;
	void DeliverGroup(FSpatialQueryServiceRayGroup& Group, ESpatialStatus Status) noexcept;
	void Advance(FSpatialQueryServiceSlot& Slot, std::size_t Rays) noexcept;

	[[nodiscard]] static bool Precedes(const FSpatialQueryServiceSlot& A, const FSpatialQueryServiceSlot& B) noexcept;
	[[nodiscard]] std::span<const std::size_t> OrderedSlots() const noexcept { return std::span{Order}.first(ActiveCount); }

	INavQuery& Nav;
	IPhysicsQuery& Physics;
	std::array<FSpatialQueryServiceSlot, FSpatialQueryServiceLimits::MaxSlots> Slots;
	std::array<FSpatialQueryServiceRayGroup, FSpatialQueryServiceLimits::MaxSlots> Groups;
	std::array<FSpatialRevision, FSpatialQueryServiceLimits::MaxTileRevisions> Revisions;
	std::array<std::size_t, FSpatialQueryServiceLimits::MaxSlots> Order;
	std::array<std::size_t, FSpatialQueryServiceLimits::MaxSlots> RayGrants;
	std::array<FSpatialRay, FSpatialLimits::MaxRays> NativeRays;
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> NativeHits;
	std::size_t ActiveCount = 0;
	std::uint64_t WorldKey = 0;
	bool bIsStopping = false;
	bool bIsTicking = false;
};
}
