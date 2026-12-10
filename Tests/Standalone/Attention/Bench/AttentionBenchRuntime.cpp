#include "AttentionBenchRunner.h"

#include "AttentionFixture.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "State/AttentionDelayQueue.h"

#include <bit>
#include <span>

namespace Nexus::Attention::Tests
{
void FAttentionBenchRunner::MakeInputs(const FAttentionBenchCase& Case, const std::size_t Sample) noexcept
{
	const FAttentionTimeUs Now = Sample * TickUs;
	const bool bIsFocused = Case.Workload == EAttentionBenchWorkload::FocusedCrowd;
	const bool bIsBurst = Case.Workload == EAttentionBenchWorkload::Saturation;
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		FAttentionSnapshot& Snapshot = Snapshots[Agent];
		Snapshot.SampleUs = Now;
		Snapshot.Heading = FAttentionFixture::Front;
		if (bIsFocused)
		{
			Snapshot.FocusDirection = FAttentionFixture::Front;
			Snapshot.FocusStrength = 1.0;
			Snapshot.CognitiveLoad = 0.6;
			Snapshot.Arousal = 0.5;
		}
		for (std::size_t Index = 0; Index < Case.CueCount; ++Index)
		{
			FAttentionCue& Cue = Cues[Agent * Case.CueCount + Index];
			Cue = FAttentionFixture::Cue(Sample * Case.CueCount + Index);
			Cue.ArrivalUs = Now;
			if (Now >= LateOffsetUs && Index % 4 == 0 && bIsBurst)
			{
				Cue.ArrivalUs -= LateOffsetUs;
			}
			if (bIsFocused && Index % 2 == 0)
			{
				Cue.Direction = FAttentionFixture::Rear;
			}
			if (Case.Workload == EAttentionBenchWorkload::IdleDiffuse)
			{
				Cue.ExplanationFactor = 0.1;
			}
			if (bIsBurst || bIsFocused)
			{
				Cue.Category = FAttentionFixture::StartleId;
				Cue.Distance = FAttentionDistance{4.0, 7.0};
			}
			if (bIsBurst)
			{
				// Unknown bearing keeps saturating lanes independent of the habituation workload.
				Cue.Direction.reset();
			}
			if (Case.bIsReplacementPressure)
			{
				constexpr double InitialExplanation = 0.9;
				constexpr double SalienceStep = 0.001;
				Cue.ExplanationFactor = InitialExplanation + static_cast<double>(Sample) * SalienceStep;
			}
		}
	}
}

bool FAttentionBenchRunner::Score(const FAttentionBenchCase& Case) noexcept
{
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		for (std::size_t Index = 0; Index < Case.CueCount; ++Index)
		{
			const std::size_t Offset = Agent * Case.CueCount + Index;
			Scores[Offset] = Attention.Evaluate({Snapshots[Agent], Cues[Offset], 0});
			if (Scores[Offset].Status != EAttentionStatus::Ok)
			{
				return false;
			}
		}
	}
	return true;
}

bool FAttentionBenchRunner::Submit(const FAttentionBenchCase& Case) noexcept
{
	const std::span<const FAttentionCue> AllCues(Cues);
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		const std::span<const FAttentionCue> Batch = AllCues.subspan(Agent * Case.CueCount, Case.CueCount);
		Submitted[Agent] = Listeners[Agent].Submit({Snapshots[Agent], Batch});
		if (Submitted[Agent].Status != EAttentionStatus::Ok)
		{
			return false;
		}
	}
	return true;
}

void FAttentionBenchRunner::ExerciseQueuePushes(const FAttentionBenchCase& Case) noexcept
{
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		IsolatedReflex.clear();
		IsolatedCognitive.clear();
		IsolatedReflexIndex.clear();
		IsolatedCognitiveIndex.clear();
		FAttentionLaneStats Reflex;
		FAttentionLaneStats Cognitive;
		const FAttentionListenerKey Listener = Snapshots[Agent].Binding.Listener;
		const bool bIsNear = Agent < Case.NearCount;
		for (std::size_t Index = 0; Index < Case.CueCount; ++Index)
		{
			const std::size_t Offset = Agent * Case.CueCount + Index;
			const FAttentionCue& Cue = Cues[Offset];
			const FAttentionScore& Score = Scores[Offset];
			if (Score.bHasReflex)
			{
				const bool bIsStartle = Score.Band == EAttentionBand::Startle;
				const FAttentionReflex Record{Listener, Cue.Key, Cue.ArrivalUs,
					Cue.ArrivalUs + FAttentionFixture::ReflexUs, Score.Band, Score.Quadrant,
					bIsStartle ? Score.Raw : Score.Effective, bIsStartle};
				FAttentionDelayQueue::Insert(
					IsolatedReflex, ReflexCapacity(Case, bIsNear), Record, Reflex, &IsolatedReflexIndex);
			}
			if (Score.bHasCognitive)
			{
				const FAttentionCognitive Record{Listener, Cue.Key, Cue.ArrivalUs,
					Cue.ArrivalUs + FAttentionFixture::CognitiveUs, Score.Band, Score.Effective};
				FAttentionDelayQueue::Insert(
					IsolatedCognitive, CognitiveCapacity(Case, bIsNear), Record, Cognitive, &IsolatedCognitiveIndex);
			}
		}
		AddDigest(IsolatedReflex.size() + IsolatedCognitive.size() + Reflex.Dropped + Cognitive.Dropped
				  + Reflex.Replaced + Cognitive.Replaced);
	}
}

bool FAttentionBenchRunner::Release(const FAttentionTimeUs NowUs) noexcept
{
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		const FAttentionReleaseRequest Request{
			Snapshots[Agent].Binding, NowUs, true, true, ReflexOutputs[Agent], CognitiveOutputs[Agent]};
		Released[Agent] = Listeners[Agent].Release(Request);
		if (Released[Agent].Status != EAttentionStatus::Ok)
		{
			return false;
		}
	}
	return true;
}

void FAttentionBenchRunner::AddDigest(const std::uint64_t Value) noexcept
{
	Counters.Digest = (Counters.Digest ^ Value) * DigestPrime;
}

void FAttentionBenchRunner::DigestReleased(const FAttentionReflex& Record) noexcept
{
	DigestReleased(FAttentionCognitive{
		Record.Listener, Record.Cue, Record.ArrivalUs, Record.ReadyUs, Record.Band, Record.Salience});
	AddDigest(static_cast<std::uint64_t>(Record.Quadrant));
	AddDigest(static_cast<std::uint64_t>(Record.bMayInterrupt));
}

void FAttentionBenchRunner::DigestReleased(const FAttentionCognitive& Record) noexcept
{
	AddDigest(Record.Listener.Id);
	AddDigest(Record.Listener.Generation);
	AddDigest(static_cast<std::uint64_t>(Record.Cue.Modality));
	AddDigest(Record.Cue.Ordinal);
	AddDigest(Record.ArrivalUs);
	AddDigest(Record.ReadyUs);
	AddDigest(static_cast<std::uint64_t>(Record.Band));
	for (const std::uint8_t Byte : std::bit_cast<std::array<std::uint8_t, sizeof(double)>>(Record.Salience))
	{
		AddDigest(Byte);
	}
}

void FAttentionBenchRunner::Collect(const FAttentionBenchCase& Case) noexcept
{
	for (std::size_t Agent = 0; Agent < Snapshots.size(); ++Agent)
	{
		const FAttentionTimeUs NowUs = Snapshots[Agent].SampleUs;
		const FAttentionResult& In = Submitted[Agent];
		const FAttentionResult& Out = Released[Agent];
		Counters.Offered += Case.CueCount;
		Counters.InboxDropped += In.InboxDropped;
		Counters.ReflexDropped += In.Reflex.Dropped;
		Counters.ReflexReplaced += In.Reflex.Replaced;
		Counters.ReflexReleased += Out.Reflex.Released;
		Counters.ReflexDeferred += Out.Reflex.Deferred;
		Counters.CognitiveDropped += In.Cognitive.Dropped;
		Counters.CognitiveReplaced += In.Cognitive.Replaced;
		Counters.CognitiveReleased += Out.Cognitive.Released;
		Counters.CognitiveDeferred += Out.Cognitive.Deferred;
		for (std::size_t Index = 0; Index < Case.CueCount; ++Index)
		{
			Counters.LateInputs += Cues[Agent * Case.CueCount + Index].ArrivalUs < NowUs ? 1U : 0U;
		}
		for (std::size_t Index = 0; Index < Out.Reflex.Released; ++Index)
		{
			const FAttentionReflex& Record = ReflexOutputs[Agent][Index];
			Counters.LateReleases += Record.ReadyUs < NowUs ? 1U : 0U;
			DigestReleased(Record);
		}
		for (std::size_t Index = 0; Index < Out.Cognitive.Released; ++Index)
		{
			const FAttentionCognitive& Record = CognitiveOutputs[Agent][Index];
			Counters.LateReleases += Record.ReadyUs < NowUs ? 1U : 0U;
			DigestReleased(Record);
		}
	}
}
}
