#include "HearingFixtureHost.h"

#include "HearingListenerSnapshot.h"
#include "Hearing/Hearing.h"

#include <algorithm>

namespace Nexus::Hearing::Tests
{
void FHearingFixtureHost::Prepare(const FHearingCount InSoundCap, const FHearingCount InPairCap)
{
	Work.reserve(InPairCap);
	WorkScratch.reserve(InPairCap);
	Categories.reserve(InSoundCap);
	CategoryScratch.reserve(InSoundCap);
	SoundCap = InSoundCap;
	PairCap = InPairCap;
	Work.clear();
	Categories.clear();
	Sounds = {};
	Listeners = nullptr;
	Hearing = nullptr;
}

bool FHearingFixtureHost::AreSoundsOrdered(const std::span<const FHearingOwnedSound> SoundRows) noexcept
{
	for (std::size_t Index = 1; Index < SoundRows.size(); ++Index)
	{
		if (SoundRows[Index - 1].Key >= SoundRows[Index].Key)
		{
			return false;
		}
	}
	return true;
}

bool FHearingFixtureHost::IsWorkBefore(const FHearingWork& Left, const FHearingWork& Right) noexcept
{
	return Left.Key < Right.Key;
}

EHearingFixtureStatus FHearingFixtureHost::Build(
	const FHearingQueryRequest& Request, FHearingQueryStats& Stats) noexcept
{
	Stats = {};
	if (Request.Sounds.size() > SoundCap)
	{
		return EHearingFixtureStatus::SoundCap;
	}
	if ((Request.bUseVectorRange && !Request.bIsOptimized) || !AreSoundsOrdered(Request.Sounds)
		|| Request.Hearing.GetCoordinateLimitM() == 0.0
		|| Request.Listeners.GetCoordinateLimitM() > Request.Hearing.GetCoordinateLimitM())
	{
		return EHearingFixtureStatus::InvalidInput;
	}

	WorkScratch.clear();
	CategoryScratch.clear();
	for (FHearingCount Index = 0; Index < Request.Sounds.size(); ++Index)
	{
		QuerySound(Request, Index, Stats);
	}
	if (Stats.EligiblePairs > PairCap)
	{
		Stats.BudgetRejectedPairs = Stats.EligiblePairs;
		return EHearingFixtureStatus::PairCap;
	}
	if (Request.bIsOptimized)
	{
		std::sort(WorkScratch.begin(), WorkScratch.end(), IsWorkBefore);
	}
	Work.swap(WorkScratch);
	Categories.swap(CategoryScratch);
	Sounds = Request.Sounds;
	Listeners = &Request.Listeners;
	Hearing = &Request.Hearing;
	bIsOptimized = Request.bIsOptimized;
	bUseCertificate = Request.bUseCertificate;
	return EHearingFixtureStatus::Ok;
}

void FHearingFixtureHost::QuerySound(
	const FHearingQueryRequest& Request, const FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept
{
	const FHearingSound& Sound = Request.Sounds[SoundIndex].Sound;
	FHearingCategoryRef& Category = CategoryScratch.emplace_back();
	++Stats.CategoryLookups;
	const EHearingStatus Status = Request.Hearing.ResolveCategory(Sound.Category, Category);
	if (Status == EHearingStatus::UnknownCategory)
	{
		++Stats.UnknownSounds;
		return;
	}
	const std::size_t ListenerCount = Request.Listeners.GetListeners().size();
	// Validate the producer data before it is used for conservative bucket culling.
	if (Status != EHearingStatus::Ok || Request.Hearing.CheckRange(Category, Sound, Sound.Source) != EHearingStatus::Ok)
	{
		Stats.InvalidPairs += ListenerCount;
		return;
	}
	if (Request.bUseVectorRange)
	{
		QueryVectorized(Request, SoundIndex, Stats);
		return;
	}
	if (Request.bIsOptimized)
	{
		for (const FHearingListenerBucket& Bucket : Request.Listeners.GetBuckets())
		{
			QueryBucket(Request, Bucket, SoundIndex, Stats);
		}
		return;
	}
	for (FHearingCount ListenerIndex = 0; ListenerIndex < ListenerCount; ++ListenerIndex)
	{
		CheckListener(Request, SoundIndex, ListenerIndex, Stats);
	}
}

double FHearingFixtureHost::MinSquaredDistance(
	const FHearingListenerBucket& Bucket, const FHearingPosition& Source) noexcept
{
	const double Dx = Source.X - std::clamp(Source.X, Bucket.Min.X, Bucket.Max.X);
	const double Dy = Source.Y - std::clamp(Source.Y, Bucket.Min.Y, Bucket.Max.Y);
	const double Dz = Source.Z - std::clamp(Source.Z, Bucket.Min.Z, Bucket.Max.Z);
	return Dx * Dx + Dy * Dy + Dz * Dz;
}

bool FHearingFixtureHost::CullBucket(const FHearingQueryRequest& Request, const FHearingListenerBucket& Bucket,
	const FHearingCount SoundIndex, FHearingQueryStats& Stats) const noexcept
{
	const double Radius = CategoryScratch[SoundIndex].GetMaxRangeM();
	++Stats.BucketsChecked;
	if (MinSquaredDistance(Bucket, Request.Sounds[SoundIndex].Sound.Source) > Radius * Radius)
	{
		++Stats.BucketsCulled;
		Stats.OutOfRangePairs += Bucket.End - Bucket.Begin;
		return true;
	}
	return false;
}

void FHearingFixtureHost::QueryBucket(const FHearingQueryRequest& Request, const FHearingListenerBucket& Bucket,
	const FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept
{
	if (CullBucket(Request, Bucket, SoundIndex, Stats))
	{
		return;
	}
	const std::span<const FHearingListenerBucketMember> Members = Request.Listeners.GetMembers();
	for (FHearingCount Index = Bucket.Begin; Index < Bucket.End; ++Index)
	{
		CheckListener(Request, SoundIndex, Members[Index].Listener, Stats);
	}
}

void FHearingFixtureHost::CheckListener(const FHearingQueryRequest& Request, const FHearingCount SoundIndex,
	const FHearingCount ListenerIndex, FHearingQueryStats& Stats) noexcept
{
	const FHearingOwnedSound& Sound = Request.Sounds[SoundIndex];
	const FHearingListener& Listener = Request.Listeners.GetListeners()[ListenerIndex];
	++Stats.ExactRangeChecks;
	const EHearingStatus Status =
		Request.Hearing.CheckRange(CategoryScratch[SoundIndex], Sound.Sound, Listener.Position);
	RecordRangeStatus(Request, SoundIndex, ListenerIndex, Status, Stats);
}

void FHearingFixtureHost::RecordRangeStatus(const FHearingQueryRequest& Request, const FHearingCount SoundIndex,
	const FHearingCount ListenerIndex, const EHearingStatus Status, FHearingQueryStats& Stats) noexcept
{
	if (Status == EHearingStatus::OutOfRange)
	{
		++Stats.OutOfRangePairs;
		return;
	}
	if (Status != EHearingStatus::Ok)
	{
		++Stats.InvalidPairs;
		return;
	}

	++Stats.EligiblePairs;
	if (WorkScratch.size() < PairCap)
	{
		const FHearingSoundKey& Sound = Request.Sounds[SoundIndex].Key;
		const FHearingListenerKey& Listener = Request.Listeners.GetListeners()[ListenerIndex].Key;
		WorkScratch.push_back({{Sound, Listener}, SoundIndex, ListenerIndex});
	}
}
} // namespace Nexus::Hearing::Tests
