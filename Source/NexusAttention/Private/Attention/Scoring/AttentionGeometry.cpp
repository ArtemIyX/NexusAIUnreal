#include "AttentionGeometry.h"

#include "../AttentionInsights.h"

#include "AttentionRules.h"
#include "Attention/Data/Structs/AttentionDirection.h"

#include <cmath>

namespace Nexus::Attention
{
bool FAttentionGeometry::IsUnit(const FAttentionDirection& Direction) noexcept
{
	constexpr double Limit = 1.0 + FAttentionRules::UnitTolerance;
	if (!(std::abs(Direction.X) <= Limit && std::abs(Direction.Y) <= Limit && std::abs(Direction.Z) <= Limit))
	{
		return false;
	}
	return std::abs(Dot(Direction, Direction) - 1.0) <= FAttentionRules::UnitTolerance;
}

EAttentionQuadrant FAttentionGeometry::GetQuadrant(
	const FAttentionDirection* const Heading, const FAttentionDirection* const Direction) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QuadrantGeometry);
	if (Heading == nullptr || Direction == nullptr)
	{
		return EAttentionQuadrant::Unknown;
	}

	const double Forward = Heading->X * Direction->X + Heading->Y * Direction->Y;
	const double Right = Heading->Y * Direction->X - Heading->X * Direction->Y;
	// Forward/rear wins an exact cardinal tie.
	if (std::abs(Forward) >= std::abs(Right))
	{
		return Forward >= 0.0 ? EAttentionQuadrant::Front : EAttentionQuadrant::Rear;
	}
	return Right >= 0.0 ? EAttentionQuadrant::Right : EAttentionQuadrant::Left;
}

bool FAttentionGeometry::HasHorizontalDirection(const FAttentionDirection& Direction) noexcept
{
	return Direction.X * Direction.X + Direction.Y * Direction.Y > FAttentionRules::MinHorizontalSquared;
}

double FAttentionGeometry::Dot(const FAttentionDirection& Left, const FAttentionDirection& Right) noexcept
{
	return (Left.X * Right.X + Left.Y * Right.Y) + Left.Z * Right.Z;
}
}
