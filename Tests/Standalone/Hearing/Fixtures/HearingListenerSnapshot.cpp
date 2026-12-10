#include "HearingListenerSnapshot.h"

#include "HearingTerrainGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

namespace Nexus::Hearing::Tests
{
bool FHearingListenerSnapshot::IsListenerBefore(const FHearingListener& Left, const FHearingListener& Right) noexcept
{
	return Left.Key < Right.Key;
}

bool FHearingListenerSnapshot::IsListenerBeforeKey(
	const FHearingListener& Left, const FHearingListenerKey& Right) noexcept
{
	return Left.Key < Right;
}

bool FHearingListenerSnapshot::IsMemberBefore(
	const FHearingListenerBucketMember& Left, const FHearingListenerBucketMember& Right) noexcept
{
	return std::tie(Left.BucketKey.X, Left.BucketKey.Y, Left.BucketKey.Z, Left.Listener)
		 < std::tie(Right.BucketKey.X, Right.BucketKey.Y, Right.BucketKey.Z, Right.Listener);
}

bool FHearingListenerSnapshot::IsSameBucket(const FHearingPosition& Left, const FHearingPosition& Right) noexcept
{
	return Left.X == Right.X && Left.Y == Right.Y && Left.Z == Right.Z;
}

bool FHearingListenerSnapshot::IsPositionValid(
	const FHearingPosition& Position, const double MaxAbsCoordinateM) noexcept
{
	return std::abs(Position.X) <= MaxAbsCoordinateM && std::abs(Position.Y) <= MaxAbsCoordinateM
		&& std::abs(Position.Z) <= MaxAbsCoordinateM;
}

bool FHearingListenerSnapshot::Prepare(const FHearingListenerConfig& Config,
	const std::span<const FHearingListener> Input, const FHearingTerrainGrid& Terrain)
{
	constexpr double MaxCoordinateM = 1.0e18;
	if (Input.size() > Config.MaxListeners || Input.size() >= (std::numeric_limits<FHearingCount>::max)()
		|| !std::isfinite(Config.BucketSizeM) || !(Config.BucketSizeM > 0.0) || !(Config.MaxAbsCoordinateM > 0.0)
		|| Config.MaxAbsCoordinateM > MaxCoordinateM || !std::isfinite(Config.MaxAbsCoordinateM / Config.BucketSizeM))
	{
		return false;
	}
	FHearingListenerSnapshot Candidate;
	Candidate.MaxAbsCoordinateM = Config.MaxAbsCoordinateM;
	Candidate.TerrainOwner = &Terrain;
	Candidate.TerrainRevision = Terrain.GetRevision();
	if (!Input.empty())
	{
		Candidate.Listeners.assign(Input.begin(), Input.end());
	}
	std::sort(Candidate.Listeners.begin(), Candidate.Listeners.end(), IsListenerBefore);
	if (!Candidate.BuildMembers(Config, Terrain))
	{
		return false;
	}
	Candidate.BuildBuckets();
	*this = std::move(Candidate);
	return true;
}

bool FHearingListenerSnapshot::BuildMembers(const FHearingListenerConfig& Config, const FHearingTerrainGrid& Terrain)
{
	TerrainCells.reserve(Listeners.size());
	Members.reserve(Listeners.size());
	for (FHearingCount Index = 0; Index < Listeners.size(); ++Index)
	{
		const FHearingListener& Listener = Listeners[Index];
		if (!IsPositionValid(Listener.Position, Config.MaxAbsCoordinateM)
			|| (Index != 0 && Listeners[Index - 1].Key.Id == Listener.Key.Id))
		{
			return false;
		}
		TerrainCells.push_back(Terrain.Lookup(Listener.Position));
		const FHearingPosition& Position = Listener.Position;
		Members.push_back({{std::floor(Position.X / Config.BucketSizeM), std::floor(Position.Y / Config.BucketSizeM),
							   std::floor(Position.Z / Config.BucketSizeM)},
			Index});
	}
	return true;
}

void FHearingListenerSnapshot::EnlargeBucket(
	FHearingListenerBucket& Bucket, const FHearingPosition& Position) const noexcept
{
	Bucket.Min.X = (std::min)(Bucket.Min.X, Position.X);
	Bucket.Min.Y = (std::min)(Bucket.Min.Y, Position.Y);
	Bucket.Min.Z = (std::min)(Bucket.Min.Z, Position.Z);
	Bucket.Max.X = (std::max)(Bucket.Max.X, Position.X);
	Bucket.Max.Y = (std::max)(Bucket.Max.Y, Position.Y);
	Bucket.Max.Z = (std::max)(Bucket.Max.Z, Position.Z);
}

void FHearingListenerSnapshot::BuildBuckets()
{
	std::sort(Members.begin(), Members.end(), IsMemberBefore);
	for (FHearingCount Index = 0; Index < Members.size(); ++Index)
	{
		const FHearingListenerBucketMember& Member = Members[Index];
		const FHearingPosition& Position = Listeners[Member.Listener].Position;
		if (Index == 0 || !IsSameBucket(Member.BucketKey, Members[Index - 1].BucketKey))
		{
			Buckets.push_back({Position, Position, Index, Index + 1U});
			continue;
		}
		FHearingListenerBucket& Bucket = Buckets.back();
		Bucket.End = Index + 1U;
		EnlargeBucket(Bucket, Position);
	}
}

FHearingTerrainCell FHearingListenerSnapshot::GetTerrainCell(const FHearingCount Index) const noexcept
{
	return TerrainCells[Index];
}

bool FHearingListenerSnapshot::MatchesTerrain(const FHearingTerrainGrid& Terrain) const noexcept
{
	return TerrainOwner == &Terrain && TerrainRevision == Terrain.GetRevision();
}

bool FHearingListenerSnapshot::IsCurrent(const FHearingListenerKey& Key) const noexcept
{
	const std::vector<FHearingListener>::const_iterator Found =
		std::lower_bound(Listeners.begin(), Listeners.end(), Key, IsListenerBeforeKey);
	return Found != Listeners.end() && Found->Key == Key;
}

std::size_t FHearingListenerSnapshot::GetStoredBytes() const noexcept
{
	return sizeof(FHearingListenerSnapshot) + Listeners.capacity() * sizeof(FHearingListener)
		 + TerrainCells.capacity() * sizeof(FHearingTerrainCell)
		 + Members.capacity() * sizeof(FHearingListenerBucketMember)
		 + Buckets.capacity() * sizeof(FHearingListenerBucket);
}
} // namespace Nexus::Hearing::Tests
