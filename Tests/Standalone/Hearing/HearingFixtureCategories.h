#pragma once

#include "Hearing/Data/Structs/HearingCategory.h"

#include <array>

namespace Nexus::Hearing::Tests
{
class FHearingFixtureCategories
{
public:
	static constexpr FHearingCategory Low{1, EHearingBand::Low, 410.0, 0.002, 6.0};
	static constexpr FHearingCategory Mid{2, EHearingBand::Mid, 190.0, 0.01, 10.0};
	static constexpr FHearingCategory High{3, EHearingBand::High, 80.0, 0.02, 15.0};
	static constexpr std::array<FHearingCategory, 3> Mixed{Low, High, Mid};
};
}
