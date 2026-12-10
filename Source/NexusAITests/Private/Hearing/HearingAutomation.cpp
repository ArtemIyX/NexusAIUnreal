#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Hearing.h"
#include "Hearing/HearingCategoryRef.h"
#include "Modules/ModuleManager.h"

#include <array>

namespace Nexus::Hearing::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHearingModuleLinkTest, "NexusAI.Hearing.ModuleLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHearingModuleLinkTest::RunTest(const FString& /*Parameters*/)
{
	TestTrue(TEXT("Plugin loaded NexusHearing"), FModuleManager::Get().IsModuleLoaded(TEXT("NexusHearing")));

	constexpr FHearingCategoryId CategoryId = 1;
	constexpr FHearingTimeUs EmissionUs = 10;
	constexpr FHearingTimeUs ExpectedArrivalUs = 1'000'010;
	constexpr double SoundLevelDb = 60.0;
	constexpr double TravelDistanceM = 343.0;
	constexpr double CategoryRangeM = 500.0;

	FHearing Hearing;
	const FHearingConfig Config;
	const std::array<FHearingCategory, 1> Categories{{{CategoryId, EHearingBand::Low, CategoryRangeM}}};
	if (!TestTrue(TEXT("Initialize exported evaluator"), Hearing.Initialize(Config, Categories) == EHearingStatus::Ok))
	{
		return false;
	}
	TestEqual(TEXT("Prepared coordinate limit"), Hearing.GetCoordinateLimitM(), Config.MaxAbsCoordinateM);

	FHearingPair Pair;
	Pair.Sound.EmissionUs = EmissionUs;
	Pair.Sound.Category = CategoryId;
	Pair.Sound.SourceDbAtReference = SoundLevelDb;
	Pair.Listener.X = TravelDistanceM;
	const std::array<FHearingPair, 1> Pairs{Pair};
	std::array<FHearingPropagationResult, 1> Results;
	if (!TestTrue(TEXT("Evaluate exported batch"), Hearing.EvaluateBatch(Pairs, Results) == EHearingStatus::Ok))
	{
		return false;
	}

	FHearingCategoryRef Category;
	if (!TestTrue(
			TEXT("Resolve exported category"), Hearing.ResolveCategory(CategoryId, Category) == EHearingStatus::Ok))
	{
		return false;
	}
	TestEqual(TEXT("Resolved range"), Category.GetMaxRangeM(), CategoryRangeM);
	TestTrue(
		TEXT("Check exported range"), Hearing.CheckRange(Category, Pair.Sound, Pair.Listener) == EHearingStatus::Ok);
	TestTrue(TEXT("Evaluate batch row"), Results[0].Status == EHearingStatus::Ok);
	TestEqual(TEXT("343 metres adds one second"), Results[0].ArrivalUs, ExpectedArrivalUs);
	TestTrue(TEXT("Direct and batch results agree"), Hearing.EvaluatePair(Pair) == Results[0]);
	TestTrue(TEXT("Resolved and batch results agree"), Hearing.EvaluateResolvedPair(Category, Pair) == Results[0]);
	return true;
}
} // namespace Nexus::Hearing::Tests

#endif
