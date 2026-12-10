#pragma once

#include "AttentionAdmission.h"
#include "AttentionBucket.h"
#include "AttentionDelayQueue.h"
#include "Attention/Data/Structs/AttentionBinding.h"
#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Attention/Data/Structs/AttentionListenerConfig.h"
#include "Attention/Data/Structs/AttentionReflex.h"

#include <memory>
#include <vector>

namespace Nexus::Attention
{
class FAttentionPrepared;
struct FAttentionRecoveryCache;
struct FAttentionReleaseRequest;
struct FAttentionResult;
struct FAttentionScoringContext;
struct FAttentionSnapshot;
struct FAttentionSubmitRequest;

class FAttentionListenerStorage
{
public:
	FAttentionListenerStorage(
		const std::shared_ptr<const FAttentionPrepared>& InProfile, const FAttentionListenerConfig& InConfig);

	[[nodiscard]] EAttentionStatus ValidateRebind(const FAttentionBinding& Next) const noexcept;
	void ResetFrom(const FAttentionListenerStorage& Previous, FAttentionResult& Stats) noexcept;
	[[nodiscard]] FAttentionResult Submit(const FAttentionSubmitRequest& Request) noexcept;
	[[nodiscard]] FAttentionResult Release(const FAttentionReleaseRequest& Request) noexcept;
	[[nodiscard]] std::size_t GetReservedBytes() const noexcept;
	[[nodiscard]] std::uint64_t GetStateDigest() const noexcept;
	[[nodiscard]] static bool IsValidConfig(const FAttentionListenerConfig& Candidate) noexcept;

private:
	[[nodiscard]] EAttentionStatus ValidateSubmit(const FAttentionSubmitRequest& Request) const noexcept;
	[[nodiscard]] EAttentionStatus BuildAdmissions(const FAttentionSubmitRequest& Request) noexcept;
	[[nodiscard]] bool HasDuplicateAdmission() const noexcept;
	[[nodiscard]] EAttentionStatus ScoreAdmission(const FAttentionScoringContext& Context, FAttentionAdmission& Entry,
		FAttentionRecoveryCache& Recovery) const noexcept;
	[[nodiscard]] FAttentionHabituation RecoverForScoring(
		std::size_t Bucket, FAttentionTimeUs NowUs, FAttentionRecoveryCache& Recovery) const noexcept;
	[[nodiscard]] bool ScheduleAdmission(
		const FAttentionScoringContext& Context, FAttentionAdmission& Entry) const noexcept;
	void ApplyHabituation(const FAttentionTimeUs NowUs) noexcept;
	static constexpr std::size_t MaxTinyInbox = 4;
	void Admit(const FAttentionSnapshot& Snapshot, FAttentionResult& Result) noexcept;
	void AdmitTiny(std::size_t Capacity, FAttentionResult& Result) noexcept;
	void QueueAdmission(const FAttentionAdmission& Entry, FAttentionResult& Result) noexcept;
	[[nodiscard]] FAttentionHabituation Recover(const FAttentionBucket& Bucket, FAttentionTimeUs NowUs) const noexcept;
	[[nodiscard]] static bool IsCueBefore(const FAttentionAdmission& Left, const FAttentionAdmission& Right) noexcept;
	[[nodiscard]] static bool HasResponse(const FAttentionAdmission& Entry) noexcept;
	[[nodiscard]] static bool IsInboxBefore(const FAttentionAdmission& Left, const FAttentionAdmission& Right) noexcept;

	std::shared_ptr<const FAttentionPrepared> Profile;
	FAttentionListenerConfig Config;
	FAttentionBinding Binding;
	std::vector<FAttentionBucket> Buckets;
	std::vector<FAttentionHabituation> PendingHabituation;
	std::vector<std::size_t> TouchedBuckets;
	std::vector<FAttentionAdmission> Admissions;
	std::vector<FAttentionReflex> Reflex;
	std::vector<FAttentionCognitive> Cognitive;
	FAttentionDelayQueue::FIndex ReflexIndex;
	FAttentionDelayQueue::FIndex CognitiveIndex;
	FAttentionTimeUs ClockUs = 0;
	FAttentionTimeUs LastSubmitUs = 0;
	bool bHasSubmitted = false;
};
}
