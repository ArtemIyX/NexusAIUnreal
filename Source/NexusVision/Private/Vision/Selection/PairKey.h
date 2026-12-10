#pragma once

#include "Vision/Data/Structs/VisionEntity.h"
#include "Vision/VisionTypes.h"
#include <compare>

namespace Nexus::Vision
{
struct FPairKey
{
	FVisionEntity Observer{};
	FVisionEntity Target{};
	FVisionAudienceId Audience = 0;
	[[nodiscard]] std::strong_ordering operator<=>(const FPairKey&) const noexcept = default;
};
}
