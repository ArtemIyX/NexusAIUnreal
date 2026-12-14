#include "Utility/Profile/UtilityProfileChoice.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/UtilityEvaluator.h"

#include <array>
#include <cstdio>

namespace Nexus::Utility::Tests
{
class FUtilityProfileChoiceTest
{
public:
	[[nodiscard]] static bool Run();
};

bool FUtilityProfileChoiceTest::Run()
{
	constexpr std::array<FUtilityBucket, 2> Buckets{{{2, 0.0}, {1, 0.0}}};
	constexpr std::array<FUtilityCandidate, 3> Options{{
		{{1, 0}, 0, true, false, 0.75F},
		{{2, 0}, 0, true, false, 0.5F},
		{{3, 0}, 1, true, false, 1.0F}
	}};
	constexpr FUtilityProfileSettings Settings{.Selection = EUtilitySelectionMode::WeightedTopN, .TopCount = 2,
		.TopWindow = 0.5F};
	std::array<FUtilityCandidateDiagnostic, Options.size()> Diagnostics;
	FUtilityRequest Request{Buckets, Options, {}, Diagnostics};
	const FUtilityResult Best = FUtilityEvaluator::Evaluate(Request);
	if (!Best.Selection || Best.Selection->Key.OptionId != 1)
	{
		return false;
	}
	bool bSawFirst = false;
	bool bSawSecond = false;
	constexpr std::uint64_t SeedCount = 32;
	for (std::uint64_t Seed = 0; Seed < SeedCount; ++Seed)
	{
		const FUtilityResult Pick = FUtilityProfileChoice::Select(Request, Settings, Seed, Best);
		const FUtilityResult Replay = FUtilityProfileChoice::Select(Request, Settings, Seed, Best);
		if (!Pick.Selection || !Replay.Selection || Pick.Selection->Key != Replay.Selection->Key
			|| Pick.Selection->Rank != Buckets.front().Rank)
		{
			return false;
		}
		bSawFirst |= Pick.Selection->Key.OptionId == 1;
		bSawSecond |= Pick.Selection->Key.OptionId == 2;
	}
	Request.Commitment = FUtilityCommitment{.CurrentKey = {2, 0}, .MinimumTicks = 5};
	const FUtilityResult Hold = FUtilityProfileChoice::Select(Request, Settings, 2, FUtilityEvaluator::Evaluate(Request));
	return bSawFirst && bSawSecond && Hold.Selection && Hold.Selection->Key.OptionId == 2
		&& Hold.Selection->Reason == EUtilitySelectionReason::MinimumDuration;
}
}

int main()
{
	if (!Nexus::Utility::Tests::FUtilityProfileChoiceTest::Run())
	{
		std::fputs("Ranked weighted selection did not preserve deterministic selection rules\n", stderr);
		return 1;
	}
	return 0;
}
