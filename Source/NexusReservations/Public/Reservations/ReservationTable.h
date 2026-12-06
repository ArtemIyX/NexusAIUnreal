#pragma once

#include "Reservations/ReservationApi.h"
#include "Reservations/Data/Enums/ReservationStatus.h"
#include "Reservations/Data/Structs/ReservationClaimRequest.h"
#include "Reservations/Data/Structs/ReservationConfig.h"
#include "Reservations/Data/Structs/ReservationReleaseRequest.h"
#include "Reservations/Data/Structs/ReservationRenewRequest.h"
#include "Reservations/Data/Structs/ReservationResourceDefinition.h"
#include "Reservations/Data/Structs/ReservationResourceState.h"
#include "Reservations/Data/Structs/ReservationSlotSnapshot.h"

#include <cstddef>
#include <memory>
#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;

// The host joins all readers and workers before ending a worker phase, reprovisioning, or destroying the table.
// Serial mode requires external serialization of mutations and queries. A token never substitutes for the job join.
class FReservationTable
{
public:
	NEXUSRESERVATIONS_API FReservationTable();
	NEXUSRESERVATIONS_API ~FReservationTable();
	FReservationTable(const FReservationTable&) = delete;
	FReservationTable& operator=(const FReservationTable&) = delete;

	// Use a nonzero incarnation unique across tables with potentially live handles, including previous provisionings.
	// Failure preserves the current table. Successful provisioning starts at tick zero with empty slots.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Initialize(
		const FReservationConfig& Config, std::span<const FReservationResourceDefinition> Definitions);

	// Runs quiescently. Invalidation precedes expiry, and same-tick cleanup is allowed.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus BeginTick(
		FReservationTick Tick, std::span<const FReservationOwner> InvalidatedOwners = {}) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus AuditOwners(
		std::span<const FReservationOwner> ActiveOwners) noexcept;

	// Serial calls require a default worker token. Claims publish a handle only on acquisition or duplicate ownership.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus TryClaim(
		const FReservationClaimRequest& Request, FReservationHandle& OutHandle) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Renew(const FReservationRenewRequest& Request) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Release(const FReservationReleaseRequest& Request) noexcept;

	// Free capacity is an observation. Only a successful claim grants a slot.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetResourceState(
		const FReservationKey& Key, FReservationResourceState& OutState) const noexcept;
	// Quiescent-only snapshot, sorted by key and fixed slot index, including free and retired slots.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetSnapshot(
		std::span<FReservationSlotSnapshot> OutSlots, std::size_t& OutCount) const noexcept;

	// Serial mode needs no worker tokens. Only the host opens and ends phases.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus BeginWorkerPhase(
		std::span<FReservationWorker> OutWorkers = {}) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus EndWorkerPhase() noexcept;

	[[nodiscard]] NEXUSRESERVATIONS_API FReservationTick GetCurrentTick() const noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API FReservationResourceIndex GetResourceCount() const noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API FReservationSlotIndex GetSlotCount() const noexcept;
	// Includes provisioned vector capacities and excludes allocator overhead.
	[[nodiscard]] NEXUSRESERVATIONS_API std::size_t GetEstimatedStorageBytes() const noexcept;

private:
	[[nodiscard]] EReservationStatus CheckQuiescence() const noexcept;
	[[nodiscard]] EReservationStatus CheckMutation(const FReservationWorker& Worker) const noexcept;
	[[nodiscard]] bool ComputeDeadline(FReservationTick LeaseTicks, FReservationTick& OutDeadline) const noexcept;
	[[nodiscard]] bool HasValidHandle(const FReservationHandle& Handle) const noexcept;
	[[nodiscard]] FReservationResourceIndex FindResource(const FReservationKey& Key) const noexcept;

	std::unique_ptr<FReservationStorage> Storage;
};
}
