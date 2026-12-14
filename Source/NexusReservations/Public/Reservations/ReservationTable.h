#pragma once

#include "Reservations/ReservationApi.h"
#include "Reservations/Data/Enums/ReservationStatus.h"
#include "Reservations/Data/Structs/ReservationClaimRequest.h"
#include "Reservations/Data/Structs/ReservationConfig.h"
#include "Reservations/Data/Structs/ReservationPreparation.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Reservations/Data/Structs/ReservationMaintenanceStats.h"
#include "Reservations/Data/Structs/ReservationReleaseRequest.h"
#include "Reservations/Data/Structs/ReservationRenewRequest.h"
#include "Reservations/Data/Structs/ReservationResourceDefinition.h"
#include "Reservations/Data/Structs/ReservationResourceState.h"
#include "Reservations/Data/Structs/ReservationSlotSnapshot.h"
#include "Reservations/Data/Structs/ReservationWorkerStats.h"

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
#include "Reservations/Testing/ReservationPublicationPause.h"
#endif

#include <cstddef>

#include <span>

namespace Nexus::Reservations
{
class FReservationStorage;
struct FReservationChange;
struct FReservationChangeResult;

// The host joins all readers and workers before ending a worker phase, reprovisioning, or destroying the table.
// Serial mode requires external serialization of mutations and queries. A token never substitutes for the job join.
class FReservationTable
{
public:
	NEXUSRESERVATIONS_API FReservationTable() noexcept;
	NEXUSRESERVATIONS_API ~FReservationTable() noexcept;
	FReservationTable(const FReservationTable&) = delete;
	FReservationTable& operator=(const FReservationTable&) = delete;

	// Allocation-free linear envelope validation and sizing; Initialize validates key uniqueness.
	// Failure preserves OutPreparation. An over-budget envelope returns ByteCapacity before duplicate validation.
	[[nodiscard]] static NEXUSRESERVATIONS_API EReservationStatus
	MeasurePreparation(const FReservationConfig& Config, std::span<const FReservationResourceDefinition> Definitions,
					   FReservationPreparation& OutPreparation) noexcept;

	// Use a nonzero incarnation unique across tables with potentially live handles, including previous provisionings.
	// Failure preserves the current table. Successful provisioning starts at tick zero with empty slots.
	// Uniqueness uses fallible sorted scratch, so allocation failure can precede duplicate diagnosis.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Initialize(const FReservationConfig& Config,
																	  std::span<const FReservationResourceDefinition> Definitions) noexcept;

	// Runs quiescently. Invalidation precedes expiry, and same-tick cleanup is allowed.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus BeginTick(FReservationTick Tick,
																	 std::span<const FReservationOwner> InvalidatedOwners = {}) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus AuditOwners(std::span<const FReservationOwner> ActiveOwners) noexcept;

	// Use a default token for serial calls outside a parallel phase. Claims publish a handle only on acquisition or duplicate ownership.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus TryClaim(const FReservationClaimRequest& Request,
																	FReservationHandle& OutHandle) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Renew(const FReservationRenewRequest& Request) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus Release(const FReservationReleaseRequest& Request) noexcept;

	// Free capacity is an observation. Only a successful claim grants a slot.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetResourceState(const FReservationKey& Key,
																			FReservationResourceState& OutState) const noexcept;
	// Quiescent-only snapshot, sorted by key and fixed slot index, including free and retired slots.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetSnapshot(std::span<FReservationSlotSnapshot> OutSlots,
																	   std::size_t& OutCount) const noexcept;

	// The host opens the phase and provides one exclusive token to each parallel worker.
	// An undersized output span leaves the phase closed and outputs unchanged. Serial mode needs no tokens.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus BeginWorkerPhase(std::span<FReservationWorker> OutWorkers = {}) noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus EndWorkerPhase() noexcept;

	// Quiescent-only read. Counts reset at phase start and survive reclamation at phase end.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetWorkerStats(FReservationWorkerIndex WorkerIndex,
																		  FReservationWorkerStats& OutStats) const noexcept;
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	// Standalone test builds only. The caller retains the gate through the worker join.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus SetPublicationPauseForTest(FReservationWorkerIndex WorkerIndex,
																					  FReservationPublicationPause* Pause) noexcept;
#endif

	// Quiescent-only read. Counts are cumulative since provisioning and include exact-generation owner audits.
	[[nodiscard]] NEXUSRESERVATIONS_API EReservationStatus GetMaintenanceStats(FReservationMaintenanceStats& OutStats) const noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API FReservationTick GetCurrentTick() const noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API FReservationResourceIndex GetResourceCount() const noexcept;
	[[nodiscard]] NEXUSRESERVATIONS_API FReservationSlotIndex GetSlotCount() const noexcept;
	// Exact facade, storage and prepared buffer payload; excludes allocator bookkeeping.
	[[nodiscard]] NEXUSRESERVATIONS_API std::size_t GetEstimatedStorageBytes() const noexcept;

private:
	[[nodiscard]] EReservationStatus CheckQuiescence() const noexcept;
	[[nodiscard]] EReservationStatus CheckMutation(const FReservationWorker& Worker) const noexcept;
	[[nodiscard]] bool ComputeDeadline(FReservationTick LeaseTicks, FReservationTick& OutDeadline) const noexcept;
	[[nodiscard]] bool HasValidHandle(const FReservationHandle& Handle) const noexcept;
	[[nodiscard]] FReservationResourceIndex FindResource(const FReservationKey& Key) const noexcept;

	[[nodiscard]] FReservationChangeResult ApplyChange(FReservationResourceIndex Resource, const FReservationChange& Change,
													   const FReservationWorker& Worker) noexcept;

	RuntimeSupport::TUnique<FReservationStorage> Storage;
};
} // namespace Nexus::Reservations
