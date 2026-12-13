#include "Attention/Attention.h"
#include "Attention/AttentionProfileLease.h"

#include "AttentionPrepared.h"
#include "AttentionScoring.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <utility>
#include <limits>

namespace Nexus::Attention
{
FAttentionProfileLease::FAttentionProfileLease() noexcept = default;
FAttentionProfileLease::~FAttentionProfileLease() noexcept = default;
FAttentionProfileLease::FAttentionProfileLease(const FAttentionProfileLease&) noexcept = default;
FAttentionProfileLease::FAttentionProfileLease(FAttentionProfileLease&&) noexcept = default;
FAttentionProfileLease& FAttentionProfileLease::operator=(const FAttentionProfileLease&) noexcept = default;
FAttentionProfileLease& FAttentionProfileLease::operator=(FAttentionProfileLease&&) noexcept = default;

FAttention::FAttention() noexcept = default;
FAttention::~FAttention() = default;

EAttentionStatus FAttention::MeasurePreparation(const FAttentionProfile& Profile, std::size_t& OutBytes) noexcept
{
	if (!FAttentionPrepared::IsValidProfile(Profile))
	{
		return EAttentionStatus::InvalidProfile;
	}
	for (std::size_t I = 0; I < Profile.Categories.size(); ++I)
	{
		for (std::size_t J = 0; J < I; ++J)
		{
			if (Profile.Categories[I].Id == Profile.Categories[J].Id)
			{
				return EAttentionStatus::InvalidProfile;
			}
		}
	}
	constexpr auto Base = RuntimeSupport::SharedAllocationSize<FAttentionPrepared>();
	constexpr auto Limit = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Profile.Categories.size() > (Limit - Base) / sizeof(FAttentionCategory))
	{
		return EAttentionStatus::InvalidProfile;
	}
	OutBytes = Base + Profile.Categories.size() * sizeof(FAttentionCategory);
	return EAttentionStatus::Ok;
}
std::size_t FAttention::GetPreparedStorageBytes() const noexcept
{
	return Prepared ? Prepared->GetPreparedStorageBytes() : 0;
}
const FAttentionProfile* FAttentionProfileLease::ReadProfile() const noexcept
{
	return Prepared ? &Prepared->GetProfile() : nullptr;
}
FAttentionRevision FAttentionProfileLease::GetRevision() const noexcept
{
	return Prepared ? Prepared->GetProfile().Revision : 0;
}
std::size_t FAttentionProfileLease::GetPreparedStorageBytes() const noexcept
{
	return Prepared ? Prepared->GetPreparedStorageBytes() : 0;
}
EAttentionStatus FAttention::PrepareProfile(const FAttentionProfile& Profile, FAttentionProfileLease& Out) noexcept
{
	std::size_t Bytes = 0;
	const auto Status = MeasurePreparation(Profile, Bytes);
	if (Status != EAttentionStatus::Ok)
	{
		return Status;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FAttentionPrepared>();
	if (!Candidate || !Candidate->Prepare(Profile))
	{
		return EAttentionStatus::AllocationFailure;
	}
	FAttentionProfileLease Result;
	Result.Prepared = std::move(Candidate);
	Out = std::move(Result);
	return EAttentionStatus::Ok;
}
EAttentionStatus FAttention::BindProfile(const FAttentionProfileLease& Profile) noexcept
{
	if (!Profile.Prepared || Profile.GetRevision() <= GetRevision())
	{
		return EAttentionStatus::InvalidProfile;
	}
	Prepared = Profile.Prepared;
	return EAttentionStatus::Ok;
}
EAttentionStatus FAttention::Prepare(const FAttentionProfile& Profile) noexcept
{
	if (Profile.Revision <= GetRevision())
	{
		return EAttentionStatus::InvalidProfile;
	}
	FAttentionProfileLease Candidate;
	const auto Status = PrepareProfile(Profile, Candidate);
	return Status == EAttentionStatus::Ok ? BindProfile(Candidate) : Status;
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
} // namespace Nexus::Attention
