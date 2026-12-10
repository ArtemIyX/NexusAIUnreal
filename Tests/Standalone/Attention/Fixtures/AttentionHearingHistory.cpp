#include "AttentionHearingHistory.h"

#include "AttentionFixture.h"
#include "AttentionHearingAdapter.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"
#include "Hearing/Reception/HearingReception.h"

namespace Nexus::Attention::Tests
{
const std::array<FAttentionHearingScenario, FAttentionHearingHistory::ScenarioCount>
	FAttentionHearingHistory::Scenarios{{
		{20.0, 80.0, 25.0, FAttentionFixture::Front, {15.0, 30.0}, 0.1, 0.0, 0.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::None, true, false, false, false},
		{60.0, 90.0, 25.0, FAttentionFixture::Rear, {35.0, 80.0}, 1.0, 0.0, 0.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::Orient, true, true, true, false},
		{60.0, 90.0, 25.0, FAttentionFixture::Rear, {35.0, 80.0}, 1.0, 1.0, 0.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::Notice, true, false, true, false},
		{6.0, 90.0, 25.0, FAttentionFixture::Rear, {3.0, 9.0}, 1.0, 1.0, 1.0, FAttentionFixture::StartleId,
			EAttentionBand::Startle, true, true, false, false},
		{8.0, 35.0, 40.0, FAttentionFixture::Rear, {5.0, 13.0}, 1.0, 1.0, 1.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::None, false, false, false, false},
		{30.0, 85.0, 24.0, FAttentionFixture::Front, {20.0, 50.0}, 1.0, 1.0, 0.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::Orient, true, true, true, true},
		{30.0, 85.0, 24.0, FAttentionFixture::Front, {20.0, 50.0}, 1.0, 0.0, 0.0, FAttentionFixture::OrdinaryId,
			EAttentionBand::Orient, true, true, true, false},
	}};

bool FAttentionHearingHistory::Prepare()
{
	constexpr double HearingRangeMetres = 500.0;
	const std::array<Hearing::FHearingCategory, 2> HeardCategories{{
		{FAttentionFixture::OrdinaryId, Hearing::EHearingBand::Low, HearingRangeMetres},
		{FAttentionFixture::StartleId, Hearing::EHearingBand::High, HearingRangeMetres},
	}};
	const std::array<FAttentionCategory, 3> Categories = FAttentionFixture::Categories();
	return Attention.Prepare(FAttentionFixture::Profile(Categories)) == EAttentionStatus::Ok
		&& HearingEngine.Initialize({}, HeardCategories) == Hearing::EHearingStatus::Ok;
}

bool FAttentionHearingHistory::Run(
	const std::size_t Index, FAttentionHearingObservation& Record, const bool bIsPositionMirrored) const noexcept
{
	Record = {};
	Record.WorkIndex = Index;
	FAttentionListener Listener;
	const FAttentionBinding Binding = MakeBinding(Index);
	if (Listener.Prepare(Attention, {Binding.Listener}).Status != EAttentionStatus::Ok)
	{
		return false;
	}
	const Hearing::FHearingPropagationResult Propagation = Propagate(Index, bIsPositionMirrored);
	if (Propagation.Status != Hearing::EHearingStatus::Ok)
	{
		return false;
	}

	Record.ArrivalUs = Propagation.ArrivalUs;
	bool bIsObserved = false;
	for (std::size_t Tick = 0; Tick <= FinalTick; ++Tick)
	{
		const FAttentionTimeUs NowUs = TickUs(Tick);
		if (!bIsObserved && NowUs >= Propagation.ArrivalUs)
		{
			if (!Receive(Listener, Propagation, Record, NowUs))
			{
				return false;
			}
			bIsObserved = true;
		}
		if (!Release(Listener, Record, Tick))
		{
			return false;
		}
	}
	Record.StateDigest = Listener.GetStateDigest();
	return bIsObserved;
}

Hearing::FHearingPropagationResult FAttentionHearingHistory::Propagate(
	const std::size_t Index, const bool bIsPositionMirrored) const noexcept
{
	constexpr FAttentionTimeUs SeedSpacingUs = 2'321;
	const FAttentionHearingScenario& Scenario = Scenarios[Index % ScenarioCount];
	Hearing::FHearingPair Pair;
	Pair.Sound.Source.X = bIsPositionMirrored ? -Scenario.PhysicalDistanceMetres : Scenario.PhysicalDistanceMetres;
	Pair.Sound.EmissionUs = (Index / ScenarioCount) * SeedSpacingUs;
	Pair.Sound.SourceDbAtReference = Scenario.SourceDb;
	Pair.Sound.Category = Scenario.Category;
	return HearingEngine.EvaluatePair(Pair);
}

bool FAttentionHearingHistory::Receive(FAttentionListener& Listener,
	const Hearing::FHearingPropagationResult& Propagation, FAttentionHearingObservation& Record,
	const FAttentionTimeUs NowUs) noexcept
{
	const FAttentionHearingScenario& Scenario = Scenarios[Record.WorkIndex % ScenarioCount];
	Hearing::FHearingReceptionSnapshot HearingSnapshot;
	HearingSnapshot.SampleTimeUs = NowUs;
	HearingSnapshot.EnvironmentDb = Scenario.NoiseFloorDb;
	HearingSnapshot.ThresholdDb = HearingThreshold;
	const Hearing::FHearingReceptionResult Reception =
		Hearing::FHearingReception::Evaluate(Propagation, HearingSnapshot);
	const FAttentionHearingEstimate Estimate{{EAttentionModality::Hearing, Record.WorkIndex}, Scenario.Category,
		Scenario.Explanation, Scenario.Direction, Scenario.Distance};
	const std::optional<FAttentionCue> Cue = FAttentionHearingAdapter::TryCapture(Propagation, Reception, Estimate);

	Record.SampleUs = NowUs;
	Record.bIsHeard = Cue.has_value();
	if (!Cue)
	{
		return Reception.Status == Hearing::EHearingReceptionStatus::Masked;
	}

	const FAttentionSnapshot Snapshot = MakeSnapshot(Record, NowUs);
	FAttentionSnapshot Stale = Snapshot;
	--Stale.Binding.Listener.Generation;
	const std::span<const FAttentionCue> Cues(&*Cue, 1);
	const std::uint64_t Before = Listener.GetStateDigest();
	if (Listener.Submit({Stale, Cues}).Status != EAttentionStatus::StaleBinding || Listener.GetStateDigest() != Before)
	{
		return false;
	}
	std::array<FAttentionDiagnostic, 1> Diagnostic{};
	if (Listener.Submit({Snapshot, Cues, Diagnostic}).Status != EAttentionStatus::Ok)
	{
		return false;
	}
	Record.Band = Diagnostic.front().Score.Band;
	return true;
}

bool FAttentionHearingHistory::Release(
	FAttentionListener& Listener, FAttentionHearingObservation& Record, const std::size_t Tick) noexcept
{
	const FAttentionTimeUs NowUs = TickUs(Tick);
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 1> Cognitive{};
	const FAttentionResult Result = Listener.Release(
		{MakeBinding(Record.WorkIndex), NowUs, true, IsCognitiveTick(Tick, Record.WorkIndex), Reflex, Cognitive});
	if (Result.Status != EAttentionStatus::Ok)
	{
		return false;
	}
	if (Result.Reflex.Released != 0)
	{
		if (Record.Reflex)
		{
			return false;
		}
		Record.Reflex = Reflex.front();
		Record.ReflexDeliveredUs = NowUs;
	}
	if (Result.Cognitive.Released != 0)
	{
		if (Record.Cognitive)
		{
			return false;
		}
		Record.Cognitive = Cognitive.front();
		Record.CognitiveDeliveredUs = NowUs;
	}
	return true;
}
}
