#pragma once

#include "Reservations/ReservationTable.h"

namespace Nexus::Reservations::Tests
{
class FReservationTreatmentScenario
{
public:
	[[nodiscard]] static bool RunExclusive();
	[[nodiscard]] static bool RunShared();

private:
	using EStatus = EReservationStatus;
	static constexpr FReservationKey Treatment{1, 21};
	static constexpr FReservationOwner FirstMedic{100, 1};
	static constexpr FReservationOwner SecondMedic{200, 1};
	static constexpr FReservationOwner RecycledMedic{100, 2};
	static constexpr std::uint64_t Lease = 3;
	static constexpr std::uint64_t ExtendedLease = 4;
	static constexpr std::int32_t Priority = 23;

	[[nodiscard]] static FReservationConfig MakeConfig(
		EReservationMode Mode, std::uint32_t Capacity, std::uint64_t Incarnation);
	[[nodiscard]] static bool CheckOccupancy(const FReservationTable& Table, std::uint32_t Occupied);
	[[nodiscard]] static bool VerifyWorkerTreatments(FReservationTable& Table);
};
}
