#include "UtilityPreparedOrder.h"

namespace Nexus::Utility
{
bool FUtilityPreparedOrder::operator()(FUtilityIndex LeftIndex, FUtilityIndex RightIndex) const
{
	const FUtilityPreparedCandidate& Left = Data.Candidates[LeftIndex];
	const FUtilityPreparedCandidate& Right = Data.Candidates[RightIndex];
	if (Left.Bucket != Right.Bucket)
	{
		return Left.Bucket < Right.Bucket;
	}
	if (Left.Weight != Right.Weight)
	{
		return Left.Weight > Right.Weight;
	}
	return Left.Key < Right.Key;
}
}
