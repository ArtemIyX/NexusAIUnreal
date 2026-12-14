#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && defined(NEXUSATTENTION_INSIGHTS) && NEXUSATTENTION_INSIGHTS

#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace Nexus::Attention::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttentionInsightsTest, "NexusAI.Attention.Insights.Admission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

class FAttentionInsightsWorkload
{
public:
	[[nodiscard]] bool Run(bool bIsSaturated, bool bHasBearingAndCurves, bool bIsLargeLane = false);
	[[nodiscard]] std::size_t GetReplacements() const noexcept { return Replacements; }
	[[nodiscard]] std::size_t GetPeakDepth() const noexcept { return PeakDepth; }

private:
	static constexpr std::size_t Samples = 101;
	static constexpr std::size_t NearCount = 100;
	static constexpr std::size_t FarCount = 500;
	static constexpr std::size_t FocusedCues = 8;
	static constexpr std::size_t SaturatedCues = 32;
	static constexpr std::size_t MaxLaneCapacity = 16;
	static constexpr std::size_t SaturatedLaneCapacity = 2;
	static constexpr std::size_t LargeLaneCapacity = 64;
	static constexpr FAttentionTimeUs TickUs = 16'667;
	static constexpr FAttentionTimeUs LateOffsetUs = 5'000;
	static constexpr FAttentionCategoryId StartleId = 2;
	static constexpr FAttentionCategoryId CurvedId = 3;
	static constexpr FAttentionDirection Front{1.0, 0.0, 0.0};
	static constexpr FAttentionDirection Rear{-1.0, 0.0, 0.0};

	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool RunSample(std::size_t Sample);
	void MakeCues(std::size_t Sample) noexcept;
	[[nodiscard]] FAttentionSnapshot MakeSnapshot(std::size_t Index, FAttentionTimeUs Now) const noexcept;
	void RecordCounters(const FAttentionResult& Totals, std::size_t PeakLaneDepth) const noexcept;

	FAttention Attention;
	std::unique_ptr<FAttentionListener[]> Listeners;
	std::vector<FAttentionCue> Cues;
	std::array<FAttentionReflex, LargeLaneCapacity> Reflex{};
	std::array<FAttentionCognitive, LargeLaneCapacity> Cognitive{};
	std::size_t ListenerCount = 0;
	std::size_t CueCount = 0;
	bool bIsBurst = false;
	bool bHasGeometry = false;
	bool bHasSeenDrops = false;
	bool bIsLarge = false;
	std::size_t Replacements = 0;
	std::size_t PeakDepth = 0;
};

bool FAttentionInsightsWorkload::Prepare()
{
	std::array<FAttentionCategory, 3> Categories{};
	Categories[0].Id = 1;
	Categories[1].Id = StartleId;
	Categories[1].Prior = 0.9;
	Categories[1].bHasStartle = true;
	Categories[2].Id = CurvedId;
	Categories[2].Snr.Count = 2;
	Categories[2].Snr.Points[0] = {0.0, 0.0};
	Categories[2].Snr.Points[1] = {10.0, 1.0};
	Categories[2].Proximity.Count = 2;
	Categories[2].Proximity.Points[0] = {0.0, 1.0};
	Categories[2].Proximity.Points[1] = {100.0, 0.5};
	FAttentionProfile Profile;
	Profile.Categories = Categories;
	if (Attention.Prepare(Profile) != EAttentionStatus::Ok)
	{
		return false;
	}
	Listeners = std::make_unique<FAttentionListener[]>(ListenerCount);
	Cues.resize(ListenerCount * CueCount);
	const std::size_t LaneCapacity =
		bIsLarge ? LargeLaneCapacity : (bIsBurst ? SaturatedLaneCapacity : MaxLaneCapacity);
	for (std::size_t Index = 0; Index < ListenerCount; ++Index)
	{
		const FAttentionListenerConfig Config{
			{Index + 1U, 1}, CueCount, Index < NearCount ? LaneCapacity : 0U, LaneCapacity};
		if (Listeners[Index].Prepare(Attention, Config).Status != EAttentionStatus::Ok)
		{
			return false;
		}
	}
	return true;
}

void FAttentionInsightsWorkload::MakeCues(const std::size_t Sample) noexcept
{
	const FAttentionTimeUs Now = Sample * TickUs;
	for (std::size_t Offset = 0; Offset < Cues.size(); ++Offset)
	{
		const std::size_t Index = Offset % CueCount;
		FAttentionCue& Cue = Cues[Offset];
		Cue.Key.Ordinal = Sample * CueCount + Index;
		Cue.ArrivalUs = Now;
		Cue.Category = bHasGeometry && Index % 2U == 0 ? CurvedId : StartleId;
		Cue.SnrDb = 8.0;
		// Rising salience exercises replacement rather than only rejection.
		Cue.ExplanationFactor = bIsLarge ? 0.9 + static_cast<double>(Sample) * 0.001 : 1.0;
		Cue.Distance = FAttentionDistance{4.0, 7.0};
		if (bIsBurst && Now >= LateOffsetUs && Index % 4U == 0)
		{
			Cue.ArrivalUs -= LateOffsetUs;
		}
		if (!bIsBurst || bHasGeometry)
		{
			Cue.Direction = Index % 2U == 0 ? Rear : Front;
		}
	}
}

FAttentionSnapshot FAttentionInsightsWorkload::MakeSnapshot(
	const std::size_t Index, const FAttentionTimeUs Now) const noexcept
{
	FAttentionSnapshot Snapshot;
	Snapshot.Binding = {{Index + 1U, 1}, Attention.GetRevision()};
	Snapshot.SampleUs = Now;
	Snapshot.Tier = Index < NearCount ? EAttentionTier::Near : EAttentionTier::Far;
	Snapshot.Heading = Front;
	if (!bIsBurst)
	{
		Snapshot.FocusDirection = Front;
		Snapshot.FocusStrength = 1.0;
		Snapshot.CognitiveLoad = 0.6;
		Snapshot.Arousal = 0.5;
	}
	return Snapshot;
}

void FAttentionInsightsWorkload::RecordCounters(
	const FAttentionResult& Totals, const std::size_t PeakLaneDepth) const noexcept
{
	TRACE_INT_VALUE(TEXT("NexusAttention/OfferedCues"), static_cast<int64>(ListenerCount * CueCount));
	TRACE_INT_VALUE(TEXT("NexusAttention/InboxDropped"), static_cast<int64>(Totals.InboxDropped));
	TRACE_INT_VALUE(
		TEXT("NexusAttention/LaneDropped"), static_cast<int64>(Totals.Reflex.Dropped + Totals.Cognitive.Dropped));
	TRACE_INT_VALUE(
		TEXT("NexusAttention/LaneReplaced"), static_cast<int64>(Totals.Reflex.Replaced + Totals.Cognitive.Replaced));
	TRACE_INT_VALUE(
		TEXT("NexusAttention/Released"), static_cast<int64>(Totals.Reflex.Released + Totals.Cognitive.Released));
	TRACE_INT_VALUE(TEXT("NexusAttention/PeakLaneDepth"), static_cast<int64>(PeakLaneDepth));
}

bool FAttentionInsightsWorkload::RunSample(const std::size_t Sample)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusAttention_ProfileSample);
	MakeCues(Sample);
	const FAttentionTimeUs Now = Sample * TickUs;
	FAttentionResult Totals;
	std::size_t PeakLaneDepth = 0;

	for (std::size_t Index = 0; Index < ListenerCount; ++Index)
	{
		const FAttentionSnapshot Snapshot = MakeSnapshot(Index, Now);
		const std::span<const FAttentionCue> Offered = std::span(Cues).subspan(Index * CueCount, CueCount);
		const FAttentionResult Submit = Listeners[Index].Submit({Snapshot, Offered});
		const FAttentionResult Release =
			Listeners[Index].Release({Snapshot.Binding, Now, true, true, Reflex, Cognitive});
		if (Submit.Status != EAttentionStatus::Ok || Release.Status != EAttentionStatus::Ok)
		{
			return false;
		}
		Totals.InboxDropped += Submit.InboxDropped;
		Totals.Reflex.Dropped += Submit.Reflex.Dropped;
		Totals.Cognitive.Dropped += Submit.Cognitive.Dropped;
		Totals.Reflex.Replaced += Submit.Reflex.Replaced;
		Totals.Cognitive.Replaced += Submit.Cognitive.Replaced;
		Totals.Reflex.Released += Release.Reflex.Released;
		Totals.Cognitive.Released += Release.Cognitive.Released;
		PeakLaneDepth = (std::max)({PeakLaneDepth, Release.Reflex.Released + Release.Reflex.Deferred,
			Release.Cognitive.Released + Release.Cognitive.Deferred});
	}
	RecordCounters(Totals, PeakLaneDepth);
	Replacements += Totals.Reflex.Replaced + Totals.Cognitive.Replaced;
	PeakDepth = (std::max)(PeakDepth, PeakLaneDepth);
	bHasSeenDrops =
		bHasSeenDrops || (Totals.InboxDropped > 0 && (Totals.Reflex.Dropped + Totals.Cognitive.Dropped) > 0);
	return Totals.InboxDropped <= ListenerCount * CueCount;
}

bool FAttentionInsightsWorkload::Run(const bool bIsSaturated, const bool bHasBearingAndCurves, const bool bIsLargeLane)
{
	bIsBurst = bIsSaturated;
	bHasGeometry = bHasBearingAndCurves;
	bIsLarge = bIsLargeLane;
	ListenerCount = bIsBurst ? NearCount + FarCount : NearCount;
	CueCount = bIsBurst ? SaturatedCues : FocusedCues;
	if (!Prepare())
	{
		return false;
	}
	for (std::size_t Sample = 0; Sample < Samples; ++Sample)
	{
		if (!RunSample(Sample))
		{
			return false;
		}
	}
	return bIsLarge ? (Replacements > 0 && PeakDepth == LargeLaneCapacity) : (!bIsBurst || bHasSeenDrops);
}

bool FAttentionInsightsTest::RunTest(const FString& /*Parameters*/)
{
	FAttentionInsightsWorkload Focused;
	TRACE_BEGIN_REGION(TEXT("NexusAttention_FocusedCrowd"));
	const bool bIsFocusedOk = Focused.Run(false, false);
	TRACE_END_REGION(TEXT("NexusAttention_FocusedCrowd"));

	FAttentionInsightsWorkload Saturated;
	TRACE_BEGIN_REGION(TEXT("NexusAttention_Saturation"));
	const bool bIsSaturatedOk = Saturated.Run(true, false);
	TRACE_END_REGION(TEXT("NexusAttention_Saturation"));

	FAttentionInsightsWorkload Directional;
	TRACE_BEGIN_REGION(TEXT("NexusAttention_DirectionalSaturation"));
	const bool bIsDirectionalOk = Directional.Run(true, true);
	TRACE_END_REGION(TEXT("NexusAttention_DirectionalSaturation"));

	FAttentionInsightsWorkload Replacing;
	TRACE_BEGIN_REGION(TEXT("NexusAttention_ReplacementPressure"));
	const bool bIsReplacingOk = Replacing.Run(true, false, true);
	TRACE_END_REGION(TEXT("NexusAttention_ReplacementPressure"));

	AddInfo(FString::Printf(TEXT("NexusAttention replacement pressure: peak lane depth %u, replacements %u"),
		static_cast<uint32>(Replacing.GetPeakDepth()), static_cast<uint32>(Replacing.GetReplacements())));
	TestTrue(TEXT("Focused crowd completes"), bIsFocusedOk);
	TestTrue(TEXT("Baseline saturation exercises both admission limits"), bIsSaturatedOk);
	TestTrue(TEXT("Directional burst exercises curves and habituation"), bIsDirectionalOk);
	TestTrue(TEXT("Larger lanes exercise full-queue replacement"), bIsReplacingOk);
	return bIsFocusedOk && bIsSaturatedOk && bIsDirectionalOk && bIsReplacingOk;
}
} // namespace Nexus::Attention::Tests

#endif
