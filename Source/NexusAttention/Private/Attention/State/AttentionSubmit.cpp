#include "AttentionListenerStorage.h"

#include "AttentionSpan.h"
#include "../Scoring/AttentionGeometry.h"
#include "../Scoring/AttentionPrepared.h"
#include "../Scoring/AttentionRules.h"
#include "../Scoring/AttentionScoring.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionDiagnostic.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"

#include <algorithm>

namespace Nexus::Attention
{
FAttentionResult FAttentionListenerStorage::Submit(const FAttentionSubmitRequest& Request) noexcept
{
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
	for (const FAttentionCue& Cue : Request.Cues)
	{
		FAttentionAdmission Entry;
		Entry.Cue = &Cue;
		Admissions.push_back(Entry);
	}
	std::sort(Admissions.begin(), Admissions.end(), IsCueBefore);
	for (std::size_t Index = 1; Index < Admissions.size(); ++Index)
	{
		if (Admissions[Index - 1].Cue->Key == Admissions[Index].Cue->Key)
		{
			return EAttentionStatus::DuplicateCue;
		}
	}
	for (FAttentionAdmission& Entry : Admissions)
	{
		const EAttentionStatus Status = ScoreAdmission(Request.Snapshot, Entry);
		if (Status != EAttentionStatus::Ok)
		{
			return Status;
		}
	}
	return EAttentionStatus::Ok;
}

EAttentionStatus FAttentionListenerStorage::ScoreAdmission(
	const FAttentionSnapshot& Snapshot, FAttentionAdmission& Entry) const noexcept
{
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
	const EAttentionQuadrant Quadrant = FAttentionGeometry::GetQuadrant(Snapshot, Cue);
	FAttentionHabituation Level = 0;
	if (Quadrant != EAttentionQuadrant::Unknown)
	{
		Entry.Bucket =
			Profile->GetCategorySlot(*Category) * FAttentionRules::QuadrantCount + static_cast<std::size_t>(Quadrant);
		Entry.Increment = Category->HabituationIncrement;
		Level = Recover(Buckets[Entry.Bucket], Snapshot.SampleUs);
	}
	Entry.Score = FAttentionScoring::Score(Profile->GetProfile(), *Category, {Snapshot, Cue, Level});
	return ScheduleAdmission(Snapshot, Entry) ? EAttentionStatus::Ok : EAttentionStatus::TimeOverflow;
}

bool FAttentionListenerStorage::IsCueBefore(const FAttentionAdmission& Left, const FAttentionAdmission& Right) noexcept
{
	return Left.Cue->Key < Right.Cue->Key;
}
}
