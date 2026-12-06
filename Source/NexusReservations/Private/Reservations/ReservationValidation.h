#pragma once

#include "Reservations/Data/Structs/ReservationKey.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

namespace Nexus::Reservations
{
struct FReservationConfig;
struct FReservationResourceDefinition;

class FReservationValidation
{
public:
	[[nodiscard]] static bool IsValidKey(const FReservationKey& Key) noexcept;
	[[nodiscard]] static bool IsValidOwner(const FReservationOwner& Owner) noexcept;
	[[nodiscard]] static bool LessKey(const FReservationKey& Left, const FReservationKey& Right) noexcept;
	[[nodiscard]] static bool LessDefinition(
		const FReservationResourceDefinition& Left, const FReservationResourceDefinition& Right) noexcept;
	[[nodiscard]] static bool AreDuplicateDefinitions(
		const FReservationResourceDefinition& Left, const FReservationResourceDefinition& Right) noexcept;
	[[nodiscard]] static bool IsSupportedConfig(const FReservationConfig& Config) noexcept;
};
}
