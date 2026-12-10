#pragma once

#include "HearingEvaluationStats.h"
#include "HearingFixtureStatus.h"
#include "HearingQueryRequest.h"
#include "HearingQueryStats.h"
#include "HearingWork.h"
#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/HearingCategoryRef.h"

#include <span>
#include <vector>

namespace Nexus::Hearing
{
struct FHearingPropagationResult;
}

namespace Nexus::Hearing::Tests
{
class FHearingTerrainGrid;
struct FHearingListenerBucket;
struct FHearingRangeCandidates;

class FHearingFixtureHost
{
public:
	void Prepare(FHearingCount SoundCap, FHearingCount PairCap);
	// A successful build retains views of the inputs until dispatch finishes.
	// Use a single coordinator. Freeze evaluator, sounds and listeners across
	// concurrent EvaluateRange calls. Each output span and stats are exclusive.
	[[nodiscard]] EHearingFixtureStatus Build(const FHearingQueryRequest& Request, FHearingQueryStats& Stats) noexcept;
	[[nodiscard]] bool EvaluateRange(const FHearingTerrainGrid& Terrain, std::size_t Begin,
		std::span<FHearingPropagationResult> Output, FHearingEvaluationStats& Stats) const noexcept;
	[[nodiscard]] std::span<const FHearingWork> GetWork() const noexcept { return Work; }
	[[nodiscard]] std::size_t GetStoredBytes() const noexcept;

private:
	[[nodiscard]] static bool AreSoundsOrdered(std::span<const FHearingOwnedSound> Sounds) noexcept;
	[[nodiscard]] static bool IsWorkBefore(const FHearingWork& Left, const FHearingWork& Right) noexcept;
	[[nodiscard]] static double MinSquaredDistance(
		const FHearingListenerBucket& Bucket, const FHearingPosition& Source) noexcept;
	static void MeasureResult(const FHearingPropagationResult& Result, FHearingEvaluationStats& Stats) noexcept;
	void QuerySound(const FHearingQueryRequest& Request, FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept;
	void QueryBucket(const FHearingQueryRequest& Request, const FHearingListenerBucket& Bucket,
		FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept;
	void CheckListener(const FHearingQueryRequest& Request, FHearingCount SoundIndex, FHearingCount ListenerIndex,
		FHearingQueryStats& Stats) noexcept;
	[[nodiscard]] bool CullBucket(const FHearingQueryRequest& Request, const FHearingListenerBucket& Bucket,
		FHearingCount SoundIndex, FHearingQueryStats& Stats) const noexcept;
	void QueryVectorized(
		const FHearingQueryRequest& Request, FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept;
	void FlushCandidates(const FHearingQueryRequest& Request, FHearingCount SoundIndex,
		FHearingRangeCandidates& Candidates, FHearingQueryStats& Stats) noexcept;
	void RecordRangeStatus(const FHearingQueryRequest& Request, FHearingCount SoundIndex, FHearingCount ListenerIndex,
		EHearingStatus Status, FHearingQueryStats& Stats) noexcept;

	FHearingCount SoundCap = 0;
	FHearingCount PairCap = 0;
	std::vector<FHearingWork> Work;
	std::vector<FHearingWork> WorkScratch;
	std::vector<FHearingCategoryRef> Categories;
	std::vector<FHearingCategoryRef> CategoryScratch;
	std::span<const FHearingOwnedSound> Sounds;
	const FHearingListenerSnapshot* Listeners = nullptr;
	const FHearing* Hearing = nullptr;
	bool bIsOptimized = false;
	bool bUseCertificate = false;
};
}
