#include "Hearing/Hearing.h"
#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cstdio>

#define REQUIRE(Expression)                                                                                                                \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(Expression))                                                                                                                 \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression);                                                                \
			return 1;                                                                                                                      \
		}                                                                                                                                  \
	} while (false)
int main()
{
	using namespace Nexus;
	Hearing::FHearingConfig Config;
	std::array<Hearing::FHearingCategory, 2> Categories{
		{{1, Hearing::EHearingBand::Low, 100, 0, 0}, {2, Hearing::EHearingBand::Mid, 100, 0, 0}}};
	Hearing::FHearingPreparation Measure{7, 8, 9};
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Hearing::FHearing::MeasurePreparation(Config, Categories, Measure) == Hearing::EHearingStatus::Ok);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && Measure.AllocationCount == 2 &&
			Measure.PeakBytes == Measure.RetainedBytes);
	Hearing::FHearing Domain;
	REQUIRE(Domain.Initialize(Config, Categories) == Hearing::EHearingStatus::Ok &&
			Domain.GetPreparedStorageBytes() == Measure.RetainedBytes);
	Hearing::FHearingPair Pair;
	Pair.Sound.Category = 1;
	Pair.Sound.SourceDbAtReference = 80;
	Pair.Listener = {1, 0, 0};
	const auto Expected = Domain.EvaluatePair(Pair);
	REQUIRE(Expected.Status == Hearing::EHearingStatus::Ok);
	for (std::size_t Index = 0; Index < Measure.AllocationCount; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Domain.Initialize(Config, Categories) == Hearing::EHearingStatus::AllocationFailure);
		REQUIRE(Domain.EvaluatePair(Pair) == Expected && Domain.GetPreparedStorageBytes() == Measure.RetainedBytes);
	}
	const auto Original = Measure;
	Categories[1].Id = 1;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Hearing::FHearing::MeasurePreparation(Config, Categories, Measure) == Hearing::EHearingStatus::InvalidConfig);
	REQUIRE(Measure.RetainedBytes == Original.RetainedBytes && Measure.PeakBytes == Original.PeakBytes &&
			Measure.AllocationCount == Original.AllocationCount);
	REQUIRE(Domain.Initialize(Config, Categories) == Hearing::EHearingStatus::InvalidConfig &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(Domain.EvaluatePair(Pair) == Expected);
	return 0;
}
