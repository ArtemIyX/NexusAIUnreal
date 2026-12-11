#include "AttentionListenerStorage.h"

#include "../Scoring/AttentionPrepared.h"
#include "../Scoring/AttentionRules.h"
#include "Attention/Data/Structs/AttentionResult.h"

namespace Nexus::Attention
{
FAttentionListenerStorage::FAttentionListenerStorage(const RuntimeSupport::TShared<const FAttentionPrepared>& InProfile,
	const FAttentionListenerConfig& InConfig) noexcept
	: Profile(InProfile)
	, Config(InConfig)
	, Binding{Config.Listener, Profile->GetProfile().Revision}
{
}

bool FAttentionListenerStorage::Prepare() noexcept
{
	const std::size_t BucketCount = Profile->GetProfile().Categories.size() * FAttentionRules::QuadrantCount;
	if (!Buckets.TryResize(BucketCount) || !PendingHabituation.TryResize(BucketCount)
		|| !TouchedBuckets.TryReserve(Config.InputCapacity) || !Admissions.TryReserve(Config.InputCapacity)
		|| !Reflex.TryReserve(Config.ReflexCapacity) || !Cognitive.TryReserve(Config.CognitiveCapacity))
	{
		return false;
	}
	if (Config.ReflexCapacity >= FAttentionDelayQueue::MinIndexedCapacity
		&& !ReflexIndex.TryReserve(Config.ReflexCapacity))
	{
		return false;
	}
	return Config.CognitiveCapacity < FAttentionDelayQueue::MinIndexedCapacity
		|| CognitiveIndex.TryReserve(Config.CognitiveCapacity);
}

bool FAttentionListenerStorage::IsValidConfig(const FAttentionListenerConfig& Candidate) noexcept
{
	constexpr std::size_t Max = FAttentionRules::MaxCapacity;
	return Candidate.Listener.Id != 0 && Candidate.Listener.Generation != 0 && Candidate.InputCapacity != 0
		&& Candidate.InputCapacity <= Max && Candidate.ReflexCapacity <= Max && Candidate.CognitiveCapacity <= Max;
}

EAttentionStatus FAttentionListenerStorage::ValidateRebind(const FAttentionBinding& Next) const noexcept
{
	if (Next.Listener.Id == Binding.Listener.Id && Next.Listener.Generation < Binding.Listener.Generation)
	{
		return EAttentionStatus::StaleBinding;
	}
	if (Next.Listener == Binding.Listener && Next.ProfileRevision <= Binding.ProfileRevision)
	{
		return EAttentionStatus::StaleBinding;
	}
	return EAttentionStatus::Ok;
}

void FAttentionListenerStorage::ResetFrom(const FAttentionListenerStorage& Previous, FAttentionResult& Stats) noexcept
{
	if (Binding.Listener != Previous.Binding.Listener)
	{
		Stats.Reflex.ExpiredGeneration = Previous.Reflex.size();
		Stats.Cognitive.ExpiredGeneration = Previous.Cognitive.size();
		return;
	}
	// A profile rebind on a live listener must not permit time travel or a second submit.
	ClockUs = Previous.ClockUs;
	LastSubmitUs = Previous.LastSubmitUs;
	bHasSubmitted = Previous.bHasSubmitted;
	Stats.Reflex.ClearedOnRebind = Previous.Reflex.size();
	Stats.Cognitive.ClearedOnRebind = Previous.Cognitive.size();
}

std::size_t FAttentionListenerStorage::GetReservedBytes() const noexcept
{
	return sizeof(FAttentionListenerStorage) + Buckets.capacity() * sizeof(FAttentionBucket)
		 + PendingHabituation.capacity() * sizeof(FAttentionHabituation)
		 + TouchedBuckets.capacity() * sizeof(std::size_t) + Admissions.capacity() * sizeof(FAttentionAdmission)
		 + Reflex.capacity() * sizeof(FAttentionReflex) + Cognitive.capacity() * sizeof(FAttentionCognitive)
		 + (ReflexIndex.capacity() + CognitiveIndex.capacity()) * sizeof(std::size_t);
}
}
