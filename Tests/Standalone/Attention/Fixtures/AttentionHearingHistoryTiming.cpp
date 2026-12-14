#include "AttentionHearingHistory.h"

#include "AttentionFixture.h"

namespace Nexus::Attention::Tests
{
FAttentionTimeUs FAttentionHearingHistory::TickUs(const std::size_t Tick) noexcept
{
	return Tick * UsPerSecond / TickRate;
}

bool FAttentionHearingHistory::IsCognitiveTick(const std::size_t Tick, const std::size_t Index) noexcept
{
	constexpr std::size_t CognitiveDivisor = 2;
	return Tick % CognitiveDivisor == Index % CognitiveDivisor;
}

FAttentionTimeUs FAttentionHearingHistory::FirstRelease(
	const FAttentionTimeUs ReadyUs, const std::size_t Index, const bool bIsCognitive) noexcept
{
	for (std::size_t Tick = 0; Tick <= FinalTick; ++Tick)
	{
		const FAttentionTimeUs At = TickUs(Tick);
		if (At >= ReadyUs && (!bIsCognitive || IsCognitiveTick(Tick, Index)))
		{
			return At;
		}
	}
	return 0;
}

FAttentionBinding FAttentionHearingHistory::MakeBinding(const std::size_t Index) noexcept
{
	constexpr FAttentionGeneration CurrentGeneration = 2;
	return {{Index + 1U, CurrentGeneration}, FAttentionFixture::Binding.ProfileRevision};
}

FAttentionSnapshot FAttentionHearingHistory::MakeSnapshot(
	const FAttentionHearingObservation& Record, const FAttentionTimeUs NowUs) noexcept
{
	const FAttentionHearingScenario& Scenario = Scenarios[Record.WorkIndex % ScenarioCount];
	FAttentionSnapshot Snapshot = FAttentionFixture::Snapshot(NowUs);
	Snapshot.Binding = MakeBinding(Record.WorkIndex);
	Snapshot.FocusDirection = FAttentionFixture::Front;
	Snapshot.FocusStrength = Scenario.Focus;
	Snapshot.CognitiveLoad = Scenario.Load;
	Snapshot.ReflexDelayFactor = static_cast<double>(ExpectedReflexLatency(Record.WorkIndex) - ReflexMin) / ReflexSpan;
	Snapshot.CognitiveDelayFactor =
		static_cast<double>(ExpectedCognitiveLatency(Record.WorkIndex) - CognitiveMin) / CognitiveSpan;
	return Snapshot;
}

FAttentionTimeUs FAttentionHearingHistory::ExpectedReflexLatency(const std::size_t Index) noexcept
{
	constexpr FAttentionTimeUs SeedStepUs = 4'500;
	return ReflexMin + (Index / ScenarioCount) * SeedStepUs;
}

FAttentionTimeUs FAttentionHearingHistory::ExpectedCognitiveLatency(const std::size_t Index) noexcept
{
	constexpr FAttentionTimeUs DiffuseBaseUs = 450'000;
	constexpr FAttentionTimeUs SeedStepUs = 8'000;
	constexpr FAttentionTimeUs PrimedDiscountUs = 100'000;
	const bool bIsPrimed = Scenarios[Index % ScenarioCount].bIsPrimed;
	return DiffuseBaseUs + (Index / ScenarioCount) * SeedStepUs - (bIsPrimed ? PrimedDiscountUs : 0U);
}

bool FAttentionHearingHistory::Verify(const FAttentionHearingObservation& Record) noexcept
{
	const FAttentionHearingScenario& Expected = Scenarios[Record.WorkIndex % ScenarioCount];
	return Record.bIsHeard == Expected.bIsHeard && Record.Band == Expected.Band
		&& Record.SampleUs == FirstRelease(Record.ArrivalUs, Record.WorkIndex, false)
		&& Record.Reflex.has_value() == Expected.bHasReflex && Record.Cognitive.has_value() == Expected.bHasCognitive
		&& VerifyReflex(Record) && VerifyCognitive(Record);
}

bool FAttentionHearingHistory::VerifyReflex(const FAttentionHearingObservation& Record) noexcept
{
	if (!Record.Reflex)
	{
		return Record.ReflexDeliveredUs == 0;
	}
	const FAttentionReflex& Output = *Record.Reflex;
	const FAttentionTimeUs Ready = Record.ArrivalUs + ExpectedReflexLatency(Record.WorkIndex);
	const bool bIsStartle = Record.Band == EAttentionBand::Startle;
	const EAttentionQuadrant Sector =
		Record.WorkIndex % ScenarioCount < PrimedScenario ? EAttentionQuadrant::Rear : EAttentionQuadrant::Front;
	return Output.ArrivalUs == Record.ArrivalUs && Output.ReadyUs == Ready
		&& Output.Listener == MakeBinding(Record.WorkIndex).Listener && Output.Cue.Ordinal == Record.WorkIndex
		&& Output.Cue.Modality == EAttentionModality::Hearing && Output.Band == Record.Band && Output.Quadrant == Sector
		&& Output.bMayInterrupt == bIsStartle
		&& Record.ReflexDeliveredUs == FirstRelease(Ready, Record.WorkIndex, false);
}

bool FAttentionHearingHistory::VerifyCognitive(const FAttentionHearingObservation& Record) noexcept
{
	if (!Record.Cognitive)
	{
		return Record.CognitiveDeliveredUs == 0;
	}
	const FAttentionCognitive& Output = *Record.Cognitive;
	const FAttentionTimeUs Ready = Record.ArrivalUs + ExpectedCognitiveLatency(Record.WorkIndex);
	return Output.ArrivalUs == Record.ArrivalUs && Output.ReadyUs == Ready
		&& Output.Listener == MakeBinding(Record.WorkIndex).Listener && Output.Cue.Ordinal == Record.WorkIndex
		&& Output.Cue.Modality == EAttentionModality::Hearing && Output.Band == Record.Band
		&& Record.CognitiveDeliveredUs == FirstRelease(Ready, Record.WorkIndex, true);
}
}
