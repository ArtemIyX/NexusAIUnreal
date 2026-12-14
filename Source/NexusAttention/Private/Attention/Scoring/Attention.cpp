#include "Attention/Attention.h"

#include "AttentionPrepared.h"
#include "AttentionScoring.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <new>
#include <utility>

namespace Nexus::Attention
{
FAttention::FAttention() noexcept = default;
FAttention::~FAttention() = default;

EAttentionStatus FAttention::Prepare(const FAttentionProfile& Profile) noexcept
{
	if (Profile.Revision <= GetRevision() || !FAttentionPrepared::IsValidProfile(Profile))
	{
		return EAttentionStatus::InvalidProfile;
	}
	try
	{
		std::shared_ptr<const FAttentionPrepared> Candidate = std::make_shared<const FAttentionPrepared>(Profile);
		const std::span<const FAttentionCategory> Categories = Candidate->GetProfile().Categories;
		for (std::size_t Index = 1; Index < Categories.size(); ++Index)
		{
			if (Categories[Index - 1].Id == Categories[Index].Id)
			{
				return EAttentionStatus::InvalidProfile;
			}
		}
		Prepared = std::move(Candidate);
		return EAttentionStatus::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EAttentionStatus::AllocationFailure;
	}
}

FAttentionRevision FAttention::GetRevision() const noexcept
{
	return Prepared ? Prepared->GetProfile().Revision : 0;
}

FAttentionScore FAttention::Evaluate(const FAttentionScoreRequest& Request) const noexcept
{
	if (!Prepared)
	{
		return {EAttentionStatus::Unprepared};
	}
	if (Request.Snapshot.Binding.ProfileRevision != GetRevision())
	{
		return {EAttentionStatus::StaleBinding};
	}
	if (!FAttentionPrepared::IsValidSnapshot(Request.Snapshot))
	{
		return {EAttentionStatus::InvalidSnapshot};
	}
	if (!FAttentionPrepared::IsValidCue(Request.Cue, Request.Snapshot.SampleUs))
	{
		return {EAttentionStatus::InvalidCue};
	}
	const FAttentionCategory* const Category = Prepared->FindCategory(Request.Cue.Category);
	if (Category == nullptr)
	{
		return {EAttentionStatus::UnknownCategory};
	}
	return FAttentionScoring::Score(Prepared->GetProfile(), *Category, Request);
}
}
