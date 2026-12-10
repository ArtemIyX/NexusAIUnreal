#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/HearingApi.h"

namespace Nexus::Hearing
{
class FHearing;

class NEXUSHEARING_API FHearingCategoryRef
{
public:
	[[nodiscard]] double GetMaxRangeM() const noexcept { return MaxRangeM; }

private:
	friend class FHearing;

	const FHearing* Owner = nullptr;
	FHearingGeneration Generation = 0;
	FHearingCount Index = 0;
	double MaxRangeM = 0.0;
};
}
