#pragma once

#include "HearingListener.h"
#include "HearingListenerBucket.h"
#include "HearingListenerBucketMember.h"
#include "HearingListenerConfig.h"
#include "HearingTerrainCell.h"

#include <span>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingTerrainGrid;

class FHearingListenerSnapshot
{
public:
	// Terrain must outlive the snapshot. Preparing it again invalidates the
	// binding and requires a new listener snapshot before dispatch.
	[[nodiscard]] bool Prepare(const FHearingListenerConfig& Config, std::span<const FHearingListener> Input,
		const FHearingTerrainGrid& Terrain);
	[[nodiscard]] std::span<const FHearingListener> GetListeners() const noexcept { return Listeners; }
	[[nodiscard]] std::span<const FHearingListenerBucket> GetBuckets() const noexcept { return Buckets; }
	[[nodiscard]] std::span<const FHearingListenerBucketMember> GetMembers() const noexcept { return Members; }
	[[nodiscard]] FHearingTerrainCell GetTerrainCell(FHearingCount Index) const noexcept;
	[[nodiscard]] bool IsCurrent(const FHearingListenerKey& Key) const noexcept;
	[[nodiscard]] bool MatchesTerrain(const FHearingTerrainGrid& Terrain) const noexcept;
	[[nodiscard]] std::size_t GetStoredBytes() const noexcept;
	[[nodiscard]] double GetCoordinateLimitM() const noexcept { return MaxAbsCoordinateM; }

private:
	[[nodiscard]] static bool IsListenerBefore(const FHearingListener& Left, const FHearingListener& Right) noexcept;
	[[nodiscard]] static bool IsListenerBeforeKey(
		const FHearingListener& Left, const FHearingListenerKey& Right) noexcept;
	[[nodiscard]] static bool IsMemberBefore(
		const FHearingListenerBucketMember& Left, const FHearingListenerBucketMember& Right) noexcept;
	[[nodiscard]] static bool IsSameBucket(const FHearingPosition& Left, const FHearingPosition& Right) noexcept;
	[[nodiscard]] static bool IsPositionValid(const FHearingPosition& Position, double MaxAbsCoordinateM) noexcept;
	[[nodiscard]] bool BuildMembers(const FHearingListenerConfig& Config, const FHearingTerrainGrid& Terrain);
	void BuildBuckets();
	void EnlargeBucket(FHearingListenerBucket& Bucket, const FHearingPosition& Position) const noexcept;

	std::vector<FHearingListener> Listeners;
	std::vector<FHearingTerrainCell> TerrainCells;
	std::vector<FHearingListenerBucketMember> Members;
	std::vector<FHearingListenerBucket> Buckets;
	const FHearingTerrainGrid* TerrainOwner = nullptr;
	FHearingGeneration TerrainRevision = 0;
	double MaxAbsCoordinateM = 0.0;
};
}
