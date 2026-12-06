#include "ReservationValidation.h"

#include "Reservations/Data/Structs/ReservationConfig.h"
#include "Reservations/Data/Structs/ReservationResourceDefinition.h"

#include <atomic>

namespace Nexus::Reservations
{
bool FReservationValidation::IsValidKey(const FReservationKey& Key) noexcept
{
	return Key.Kind != 0 && Key.Id != 0;
}

bool FReservationValidation::IsValidOwner(const FReservationOwner& Owner) noexcept
{
	return Owner.Id != 0 && Owner.Generation != 0;
}

bool FReservationValidation::LessKey(const FReservationKey& Left, const FReservationKey& Right) noexcept
{
	return Left.Kind < Right.Kind || (Left.Kind == Right.Kind && Left.Id < Right.Id);
}

bool FReservationValidation::LessDefinition(
	const FReservationResourceDefinition& Left, const FReservationResourceDefinition& Right) noexcept
{
	return LessKey(Left.Key, Right.Key);
}

bool FReservationValidation::AreDuplicateDefinitions(
	const FReservationResourceDefinition& Left, const FReservationResourceDefinition& Right) noexcept
{
	return Left.Key == Right.Key;
}

bool FReservationValidation::IsSupportedConfig(const FReservationConfig& Config) noexcept
{
	if (Config.Mode != EReservationMode::Serial && Config.Mode != EReservationMode::Parallel)
	{
		return false;
	}
	if (Config.Mode == EReservationMode::Parallel)
	{
		const std::atomic<FReservationResourceIndex> Index{0};
		if (Config.WorkerCount == 0 || Config.ScratchSlotsPerWorker == 0 || !Index.is_lock_free())
		{
			return false;
		}
	}
	return Config.MaxResources != 0 && Config.MaxResources != FReservationLimits::InvalidResourceIndex
		&& Config.MaxSlotsPerResource != 0 && Config.MaxSlotsPerResource != FReservationLimits::InvalidSlotIndex
		&& Config.MaxTotalSlots != 0 && Config.MaxTotalSlots != FReservationLimits::InvalidSlotIndex
		&& Config.MaxLeaseTicks != 0 && Config.MaxGeneration != 0
		&& Config.WorkerCount <= FReservationLimits::MaxWorkers && Config.PublicationAttempts != 0
		&& Config.PublicationAttempts <= FReservationLimits::MaxPublicationAttempts && Config.ExpiryWheelSize != 0
		&& Config.ExpiryWheelSize <= FReservationLimits::MaxExpiryWheelSize;
}
}
