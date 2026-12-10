#include "AttentionListenerStorage.h"

#include "../AttentionInsights.h"
#include "AttentionDeadline.h"
#include "AttentionRecoveryCache.h"
#include "AttentionSpan.h"
#include "../Scoring/AttentionGeometry.h"
#include "../Scoring/AttentionPrepared.h"
#include "../Scoring/AttentionRules.h"
#include "../Scoring/AttentionScoring.h"
#include "../Scoring/AttentionScoringContext.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionDiagnostic.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"

#include <algorithm>
#include <compare>

namespace Nexus::Attention
{
FAttentionResult FAttentionListenerStorage::Submit(const FAttentionSubmitRequest& Request) noexcept
{
	NEXUSATTENTION_CPU_SCOPE(NexusAttention_Submit);
	NEXUSATTENTION_DETAIL_SUBMIT();
	const EAttentionStatus Status = ValidateSubmit(Request);
	if (Status != EAttentionStatus::Ok)
	{
		return {Status};
	}
	const EAttentionStatus Built = BuildAdmissions(Request);
	if (Built != EAttentionStatus::Ok)
	{
		Admissions.clear();
		return {Built};
	}
	NEXUSATTENTION_DETAIL_RECORD_REUSE(Admissions);
	// The entire request is now valid. Everything below uses only reserved storage.
	for (std::size_t Index = 0; Index < Admissions.size() && !Request.Diagnostics.empty(); ++Index)
	{
		Request.Diagnostics[Index] = {Admissions[Index].Cue->Key, Admissions[Index].Score};
	}
	FAttentionResult Result{EAttentionStatus::Ok};
	ApplyHabituation(Request.Snapshot.SampleUs);
	Admit(Request.Snapshot, Result);
	Admissions.clear();
	ClockUs = Request.Snapshot.SampleUs;
	LastSubmitUs = ClockUs;
	bHasSubmitted = true;
	return Result;
}

EAttentionStatus FAttentionListenerStorage::ValidateSubmit(const FAttentionSubmitRequest& Request) const noexcept
{
	NEXUSATTENTION_CPU_SCOPE(NexusAttention_ValidateSubmit);
	const FAttentionSnapshot& Snapshot = Request.Snapshot;
	if (Snapshot.Binding != Binding)
	{
		return EAttentionStatus::StaleBinding;
	}
	if (Snapshot.SampleUs < ClockUs)
	{
		return EAttentionStatus::ClockRegression;
	}
	if (bHasSubmitted && Snapshot.SampleUs == LastSubmitUs)
	{
		return EAttentionStatus::DuplicateTick;
	}
	if (Request.Cues.size() > Config.InputCapacity)
	{
		return EAttentionStatus::IngressCapacity;
	}
	if (!Request.Diagnostics.empty() && Request.Diagnostics.size() < Request.Cues.size())
	{
		return EAttentionStatus::OutputCapacity;
	}
	if (FAttentionSpan::Overlaps(Request.Cues, Request.Diagnostics))
	{
		return EAttentionStatus::OutputOverlap;
	}
	return FAttentionPrepared::IsValidSnapshot(Snapshot) ? EAttentionStatus::Ok : EAttentionStatus::InvalidSnapshot;
}

EAttentionStatus FAttentionListenerStorage::BuildAdmissions(const FAttentionSubmitRequest& Request) noexcept
{
	{
		NEXUSATTENTION_CPU_SCOPE(NexusAttention_OrderAndDeduplicate);
		bool bNeedsReorder = false;
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_ConstructAdmissions);
			const FAttentionCue* Previous = nullptr;
			for (const FAttentionCue& Cue : Request.Cues)
			{
				if (!bNeedsReorder && Previous != nullptr)
				{
					const std::strong_ordering Order = Previous->Key <=> Cue.Key;
					if (Order == std::strong_ordering::equal)
					{
						return EAttentionStatus::DuplicateCue;
					}
					bNeedsReorder = Order == std::strong_ordering::greater;
				}
				FAttentionAdmission Entry;
				Entry.Cue = &Cue;
				Admissions.push_back(Entry);
				Previous = &Cue;
			}
		}
		if (bNeedsReorder)
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_ReorderAdmissions);
			std::sort(Admissions.begin(), Admissions.end(), IsCueBefore);
			if (HasDuplicateAdmission())
			{
				return EAttentionStatus::DuplicateCue;
			}
		}
	}
	NEXUSATTENTION_CPU_SCOPE(NexusAttention_ValidateScoreAndSchedule);
	FAttentionScoringContext Context = FAttentionScoring::Prepare(Profile->GetProfile(), Request.Snapshot);
	Context.ReflexDelayUs =
		FAttentionDeadline::CalculateDelay(Context.Profile.ReflexLatency, Request.Snapshot.ReflexDelayFactor);
	Context.CognitiveDelayUs =
		FAttentionDeadline::CalculateDelay(Context.Profile.CognitiveLatency, Request.Snapshot.CognitiveDelayFactor);
	FAttentionRecoveryCache Recovery;
	for (FAttentionAdmission& Entry : Admissions)
	{
		const EAttentionStatus Status = ScoreAdmission(Context, Entry, Recovery);
		if (Status != EAttentionStatus::Ok)
		{
			return Status;
		}
	}
	return EAttentionStatus::Ok;
}

EAttentionStatus FAttentionListenerStorage::ScoreAdmission(const FAttentionScoringContext& Context,
	FAttentionAdmission& Entry, FAttentionRecoveryCache& Recovery) const noexcept
{
	const FAttentionSnapshot& Snapshot = Context.Snapshot;
	const FAttentionCue& Cue = *Entry.Cue;
	if (!FAttentionPrepared::IsValidCue(Cue, Snapshot.SampleUs))
	{
		return EAttentionStatus::InvalidCue;
	}
	const FAttentionCategory* const Category = Profile->FindCategory(Cue.Category);
	if (Category == nullptr)
	{
		return EAttentionStatus::UnknownCategory;
	}
	const FAttentionDirection* const Direction = FAttentionScoring::GetHorizontalCue(Cue);
	const EAttentionQuadrant Quadrant = FAttentionGeometry::GetQuadrant(Context.Heading, Direction);
	FAttentionHabituation Level = 0;
	if (Quadrant != EAttentionQuadrant::Unknown)
	{
		Entry.Bucket =
			Profile->GetCategorySlot(*Category) * FAttentionRules::QuadrantCount + static_cast<std::size_t>(Quadrant);
		Entry.Increment = Category->HabituationIncrement;
		Level = RecoverForScoring(Entry.Bucket, Snapshot.SampleUs, Recovery);
	}
	Entry.Score = FAttentionScoring::ScorePrepared(Context, *Category, {Snapshot, Cue, Level}, Quadrant, Direction);
	return ScheduleAdmission(Context, Entry) ? EAttentionStatus::Ok : EAttentionStatus::TimeOverflow;
}

FAttentionHabituation FAttentionListenerStorage::RecoverForScoring(
	const std::size_t Bucket, const FAttentionTimeUs NowUs, FAttentionRecoveryCache& Recovery) const noexcept
{
	if (Bucket == Recovery.FirstBucket)
	{
		return Recovery.FirstLevel;
	}
	if (Bucket == Recovery.SecondBucket)
	{
		return Recovery.SecondLevel;
	}
	const FAttentionHabituation Level = Recover(Buckets[Bucket], NowUs);
	Recovery.SecondBucket = Recovery.FirstBucket;
	Recovery.SecondLevel = Recovery.FirstLevel;
	Recovery.FirstBucket = Bucket;
	Recovery.FirstLevel = Level;
	return Level;
}

bool FAttentionListenerStorage::HasDuplicateAdmission() const noexcept
{
	for (std::size_t Index = 1; Index < Admissions.size(); ++Index)
	{
		if (Admissions[Index - 1].Cue->Key == Admissions[Index].Cue->Key)
		{
			return true;
		}
	}
	return false;
}

bool FAttentionListenerStorage::IsCueBefore(const FAttentionAdmission& Left, const FAttentionAdmission& Right) noexcept
{
	return Left.Cue->Key < Right.Cue->Key;
}
}
