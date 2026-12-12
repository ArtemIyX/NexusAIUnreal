#pragma once

#include "SpatialQueryServiceTestNav.h"
#include "SpatialQueryTestScene.h"
#include "Spatial/SpatialQueryService.h"

namespace Nexus::Spatial::Tests
{
class FSpatialQueryServiceTest
{
public:
	[[nodiscard]] static bool CheckAdmissionAndReuse() noexcept;
	[[nodiscard]] static bool CheckSharedCancellation() noexcept;
	[[nodiscard]] static bool CheckAllRetired(bool bUseStale) noexcept;
	[[nodiscard]] static bool CheckPressure() noexcept;
	[[nodiscard]] static bool CheckDispatchOrder() noexcept;
	[[nodiscard]] static bool CheckDestinationFailure(ESpatialStatus Failure) noexcept;
	[[nodiscard]] static bool CheckSearchGrouping() noexcept;
	[[nodiscard]] static bool CheckPathContexts() noexcept;
	[[nodiscard]] static bool CheckOverwatchAdmission() noexcept;
	[[nodiscard]] static bool CheckOverwatchGrouping() noexcept;
	[[nodiscard]] static bool CheckOverwatchBudget() noexcept;
	[[nodiscard]] static bool CheckOverwatchDrain(bool bUseStale) noexcept;
	[[nodiscard]] static bool CheckDestinationLimit() noexcept;
	[[nodiscard]] static bool CheckSlotLimit() noexcept;

private:
	[[nodiscard]] static bool Start(FSpatialQueryTestScene& Scene, FSpatialQueryServiceTestNav& Nav,
		FSpatialQueryService& Service) noexcept;
	[[nodiscard]] static bool Add(FSpatialQueryService& Service, const FSpatialQueryTestScene& Scene,
		std::uint64_t Requester, FSpatialQueryServiceTicket& Out) noexcept;
};
}
