#include "Hearing/Hearing.h"

#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/HearingCategoryRef.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <array>
#include <cstdio>

namespace Nexus::Hearing::Tests
{
class FHearingAllocationTest
{
public:
	[[nodiscard]] static bool Run()
	{
		constexpr std::array<FHearingCategory, 1> Initial{{{4, EHearingBand::Low, 1'000.0}}};
		constexpr std::array<FHearingCategory, 1> Replacement{{{5, EHearingBand::Low, 2'000.0}}};
		FHearing Hearing;
		FHearingCategoryRef Category;
		if (Hearing.Initialize({}, Initial) != EHearingStatus::Ok
			|| Hearing.ResolveCategory(Initial.front().Id, Category) != EHearingStatus::Ok)
		{
			return false;
		}

		FHearing Probe;
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		if (Probe.Initialize({}, Replacement) != EHearingStatus::Ok)
		{
			return false;
		}

		const std::size_t Required = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		const FHearingPair Pair{{0, Initial.front().Id, {}, 90.0}, {}, {}};
		for (std::size_t FailureIndex = 0; FailureIndex < Required; ++FailureIndex)
		{
			{
				const RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
				if (Hearing.Initialize({}, Replacement) != EHearingStatus::AllocationFailure)
				{
					return false;
				}
			}
			if (Hearing.EvaluateResolvedPair(Category, Pair).Status != EHearingStatus::Ok)
			{
				return false;
			}
		}
		return Required > 0 && Hearing.Initialize({}, Replacement) == EHearingStatus::Ok
			&& Hearing.EvaluateResolvedPair(Category, Pair).Status == EHearingStatus::StaleCategory;
	}
};
} // namespace Nexus::Hearing::Tests

int main()
{
	if (!Nexus::Hearing::Tests::FHearingAllocationTest::Run())
	{
		std::fputs("Hearing allocation failure changed the active state\n", stderr);
		return 1;
	}
	return 0;
}
