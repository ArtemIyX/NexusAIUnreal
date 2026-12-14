#include "AttentionListenerStorage.h"

#include "../Scoring/AttentionPrepared.h"
#include "../Scoring/AttentionRules.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Attention.h"
#include <limits>

namespace Nexus::Attention
{
FAttentionListenerStorage::FAttentionListenerStorage(const RuntimeSupport::TShared<const FAttentionPrepared>& InProfile,
													 const FAttentionListenerConfig& InConfig) noexcept
	: Profile(InProfile), Config(InConfig), Binding{Config.Listener, Profile->GetProfile().Revision}
{
}

bool FAttentionListenerStorage::Prepare() noexcept
{
	const std::size_t BucketCount = Profile->GetProfile().Categories.size() * FAttentionRules::QuadrantCount;
	if (!Buckets.TryResize(BucketCount) || !PendingHabituation.TryResize(BucketCount) || !TouchedBuckets.TryReserve(Config.InputCapacity) ||
		!Admissions.TryReserve(Config.InputCapacity) || !Reflex.TryReserve(Config.ReflexCapacity) ||
		!Cognitive.TryReserve(Config.CognitiveCapacity))
	{
		return false;
	}
	if (Config.ReflexCapacity >= FAttentionDelayQueue::MinIndexedCapacity && !ReflexIndex.TryReserve(Config.ReflexCapacity))
	{
		return false;
	}
	return Config.CognitiveCapacity < FAttentionDelayQueue::MinIndexedCapacity || CognitiveIndex.TryReserve(Config.CognitiveCapacity);
}

bool FAttentionListenerStorage::IsValidConfig(const FAttentionListenerConfig& Candidate) noexcept
{
	constexpr std::size_t Max = FAttentionRules::MaxCapacity;
	return Candidate.Listener.Id != 0 && Candidate.Listener.Generation != 0 && Candidate.InputCapacity != 0 &&
		   Candidate.InputCapacity <= Max && Candidate.ReflexCapacity <= Max && Candidate.CognitiveCapacity <= Max;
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

EAttentionStatus FAttentionListenerStorage::MeasurePreparation(const FAttentionProfile& CandidateProfile,
															   const FAttentionListenerConfig& Candidate, std::size_t& OutBytes) noexcept
{
	std::size_t ProfileBytes = 0;
	const auto Status = FAttention::MeasurePreparation(CandidateProfile, ProfileBytes);
	if (Status != EAttentionStatus::Ok)
	{
		return Status;
	}
	if (!IsValidConfig(Candidate))
	{
		return EAttentionStatus::InvalidConfig;
	}
	std::size_t Bytes = sizeof(FAttentionListenerStorage);
	constexpr auto Limit = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	auto Add = [&Bytes](std::size_t Count, std::size_t Size)
	{
		if (Count > (Limit - Bytes) / Size)
		{
			return false;
		}
		Bytes += Count * Size;
		return true;
	};
	const auto Count = CandidateProfile.Categories.size() * FAttentionRules::QuadrantCount;
	if (!Add(Count, sizeof(FAttentionBucket)) || !Add(Count, sizeof(FAttentionHabituation)) ||
		!Add(Candidate.InputCapacity, sizeof(std::size_t)) || !Add(Candidate.InputCapacity, sizeof(FAttentionAdmission)) ||
		!Add(Candidate.ReflexCapacity, sizeof(FAttentionReflex)) || !Add(Candidate.CognitiveCapacity, sizeof(FAttentionCognitive)) ||
		!Add(Candidate.ReflexCapacity >= FAttentionDelayQueue::MinIndexedCapacity ? Candidate.ReflexCapacity : 0, sizeof(std::size_t)) ||
		!Add(Candidate.CognitiveCapacity >= FAttentionDelayQueue::MinIndexedCapacity ? Candidate.CognitiveCapacity : 0,
			 sizeof(std::size_t)))
	{
		return EAttentionStatus::InvalidConfig;
	}
	OutBytes = Bytes;
	return EAttentionStatus::Ok;
}
FAttentionResult FAttentionListenerStorage::ResetBinding(FAttentionListenerKey Next) noexcept
{
	if (!Next.Id || !Next.Generation)
	{
		return {EAttentionStatus::InvalidConfig};
	}
	if (Next.Generation <= Binding.Listener.Generation)
	{
		return {EAttentionStatus::StaleBinding};
	}
	FAttentionResult Result{EAttentionStatus::Ok};
	Result.Reflex.ExpiredGeneration = Reflex.size();
	Result.Cognitive.ExpiredGeneration = Cognitive.size();
	std::fill(Buckets.begin(), Buckets.end(), FAttentionBucket{});
	std::fill(PendingHabituation.begin(), PendingHabituation.end(), FAttentionHabituation{});
	TouchedBuckets.clear();
	Admissions.clear();
	Reflex.clear();
	Cognitive.clear();
	ReflexIndex.clear();
	CognitiveIndex.clear();
	Binding.Listener = Next;
	Config.Listener = Next;
	LastSubmitUs = 0;
	bHasSubmitted = false;
	return Result;
}
EAttentionStatus FAttentionListenerStorage::CancelCue(FAttentionBinding CurrentBinding, FAttentionCueKey Cue) noexcept
{
	if (CurrentBinding != Binding)
	{
		return EAttentionStatus::StaleBinding;
	}
	if (!Cue.Ordinal || Cue.Modality > EAttentionModality::Smell)
	{
		return EAttentionStatus::InvalidCue;
	}
	auto Remove = [Cue](auto& Queue, auto& Index)
	{
		if (!Queue.empty())
		{
			const auto End = std::remove_if(Queue.begin(), Queue.end(), [Cue](const auto& Entry) { return Entry.Cue == Cue; });
			if (End != Queue.end())
			{
				Queue.erase(End, Queue.end());
				Index.clear();
			}
		}
	};
	Remove(Reflex, ReflexIndex);
	Remove(Cognitive, CognitiveIndex);
	return EAttentionStatus::Ok;
}

std::size_t FAttentionListenerStorage::GetReservedBytes() const noexcept
{
	return sizeof(FAttentionListenerStorage) + Buckets.capacity() * sizeof(FAttentionBucket) +
		   PendingHabituation.capacity() * sizeof(FAttentionHabituation) + TouchedBuckets.capacity() * sizeof(std::size_t) +
		   Admissions.capacity() * sizeof(FAttentionAdmission) + Reflex.capacity() * sizeof(FAttentionReflex) +
		   Cognitive.capacity() * sizeof(FAttentionCognitive) + (ReflexIndex.capacity() + CognitiveIndex.capacity()) * sizeof(std::size_t);
}
} // namespace Nexus::Attention
