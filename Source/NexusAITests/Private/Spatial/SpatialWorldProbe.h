#pragma once

#include "Spatial/SpatialNavSnapshot.h"
#include <array>

namespace Nexus::Spatial::Tests
{
struct FSpatialWorldProbe
{
	[[nodiscard]] const FSpatialNavLease* FindSnapshot(const FSpatialRevision& Revision) const noexcept;
	void Pump() noexcept;

	static constexpr std::size_t MaxSnapshots = 3;
	std::array<FSpatialNavLease, MaxSnapshots> Snapshots;
	std::array<FSpatialRevision, MaxSnapshots> AdmissionOrder;
	void (*OnPump)(void*) noexcept = nullptr;
	void (*OnNavCreate)(void*) noexcept = nullptr;
	void (*OnProject)(void*) noexcept = nullptr;
	bool bRejectsProjection = false;
	void* CallbackContext = nullptr;
	std::size_t Admissions = 0;
	std::size_t Projections = 0;
	std::size_t PhysicsRevisionUpdates = 0;
	std::uint32_t PhysicsCreations = 0;
	std::uint32_t CapacityRejections = 0;
	std::uint32_t Pumps = 0;
	std::uint32_t Submissions = 0;
	std::uint32_t Cancellations = 0;
	std::uint32_t CancelledPolls = 0;
	std::uint32_t Shutdowns = 0;
	bool bHoldsResults = false;
	bool bDestroyedWithPending = false;
	bool bDetachedInsidePump = false;
};
}
