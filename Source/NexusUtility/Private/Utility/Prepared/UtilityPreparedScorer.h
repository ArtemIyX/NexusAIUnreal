#pragma once

#include "../Data/Structs/UtilityPreparedLane.h"
#include "../Data/Structs/UtilityPreparedWork.h"

namespace Nexus::Utility
{
struct FUtilityPreparedCandidate;
struct FUtilityPreparedConsideration;
struct FUtilityPreparedData;

class FUtilityPreparedScorer
{
public:
	using FLanes = std::array<FUtilityPreparedLane, FUtilityPreparedWork::LaneCount>;

	static void Score(const FUtilityPreparedData& Data, FLanes& Lanes, FUtilityIndex CandidateIndex,
		const FUtilityPreparedWork::FMask& Selected);

private:
	static void Accumulate(
		const FUtilityPreparedData& Data, const FLanes& Lanes, FUtilityIndex ValueIndex, FUtilityPreparedWork& Work);
	[[nodiscard]] static FUtilityScore Sample(
		const FUtilityPreparedData& Data, const FUtilityPreparedConsideration& Consideration, FUtilityScore Normalized);
	static void Finish(const FUtilityPreparedData& Data, FUtilityPreparedLane& Lane, FUtilityIndex CandidateIndex,
		const FUtilityPreparedWork& Work, FUtilityIndex LaneIndex);
};
}
