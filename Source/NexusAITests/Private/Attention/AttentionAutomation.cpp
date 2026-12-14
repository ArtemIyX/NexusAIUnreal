#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "Modules/ModuleManager.h"

#include <array>

namespace Nexus::Attention::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttentionModuleLinkTest, "NexusAI.Attention.ModuleLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAttentionModuleLinkTest::RunTest(const FString& /*Parameters*/)
{
	TestTrue(TEXT("Plugin loaded NexusAttention"), FModuleManager::Get().IsModuleLoaded(TEXT("NexusAttention")));
	constexpr FAttentionCategoryId CategoryId = 1;
	constexpr FAttentionBinding Binding{{42, 1}, 1};
	constexpr FAttentionTimeUs ArrivalUs = 10;
	constexpr FAttentionTimeUs ExpectedReflexUs = 150'010;
	constexpr FAttentionTimeUs ExpectedCognitiveUs = 450'010;

	FAttention Attention;
	std::array<FAttentionCategory, 1> Categories{};
	Categories[0].Id = CategoryId;
	FAttentionProfile Profile;
	Profile.Categories = Categories;
	if (!TestTrue(TEXT("Prepare portable profile across DLL"), Attention.Prepare(Profile) == EAttentionStatus::Ok))
	{
		return false;
	}

	FAttentionListener Listener;
	if (!TestTrue(TEXT("Bind portable listener across DLL"),
			Listener.Prepare(Attention, {Binding.Listener}).Status == EAttentionStatus::Ok))
	{
		return false;
	}
	TestEqual(TEXT("Prepared revision"), Attention.GetRevision(), Binding.ProfileRevision);

	FAttentionSnapshot Snapshot;
	Snapshot.Binding = Binding;
	Snapshot.SampleUs = ArrivalUs;
	std::array<FAttentionCue, 1> Cues{};
	Cues[0].ArrivalUs = ArrivalUs;
	Cues[0].Category = CategoryId;
	const FAttentionScore Score = Attention.Evaluate({Snapshot, Cues[0]});
	TestTrue(TEXT("Exported pure evaluator returns both paths"), Score.Status == EAttentionStatus::Ok
		&& Score.Band == EAttentionBand::Orient && Score.bHasReflex && Score.bHasCognitive);

	if (!TestTrue(TEXT("Submit listener work"), Listener.Submit({Snapshot, Cues}).Status == EAttentionStatus::Ok))
	{
		return false;
	}
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 1> Cognitive{};
	const FAttentionResult Released = Listener.Release({Binding, ExpectedCognitiveUs, true, true, Reflex, Cognitive});
	TestTrue(TEXT("Release both independently timed lanes"), Released.Status == EAttentionStatus::Ok
		&& Released.Reflex.Released == 1 && Released.Cognitive.Released == 1);
	TestEqual(TEXT("Reflex deadline"), Reflex[0].ReadyUs, ExpectedReflexUs);
	TestEqual(TEXT("Cognitive deadline"), Cognitive[0].ReadyUs, ExpectedCognitiveUs);
	return true;
}
}

#endif
