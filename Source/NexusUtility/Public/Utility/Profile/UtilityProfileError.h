#pragma once

#include "Utility/Profile/UtilityProfileStatus.h"

namespace Nexus::Utility
{
struct FUtilityProfileError
{
	EUtilityProfileStatus Status = EUtilityProfileStatus::Success;
	std::uint32_t Id = 0;

	[[nodiscard]] explicit operator bool() const noexcept { return Status != EUtilityProfileStatus::Success; }
};
}
