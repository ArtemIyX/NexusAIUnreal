#include "AttentionGeometry.h"

#include "AttentionRules.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <algorithm>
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
	const FAttentionSnapshot& Snapshot, const FAttentionCue& Cue) noexcept
{
	if (!Snapshot.Heading || !Cue.Direction || !HasHorizontalDirection(*Snapshot.Heading)
		|| !HasHorizontalDirection(*Cue.Direction))
	{
		return EAttentionQuadrant::Unknown;
	}

	const FAttentionDirection& Heading = *Snapshot.Heading;
	const FAttentionDirection& Direction = *Cue.Direction;
	const double Forward = Heading.X * Direction.X + Heading.Y * Direction.Y;
	const double Right = Heading.Y * Direction.X - Heading.X * Direction.Y;
	// Forward/rear wins an exact cardinal tie.
	if (std::abs(Forward) >= std::abs(Right))
	{
		return Forward >= 0.0 ? EAttentionQuadrant::Front : EAttentionQuadrant::Rear;
	}
	return Right >= 0.0 ? EAttentionQuadrant::Right : EAttentionQuadrant::Left;
}

double FAttentionGeometry::GetFocusGain(
	const FAttentionProfile& Profile, const FAttentionSnapshot& Snapshot, const FAttentionCue& Cue) noexcept
{
	if (!Snapshot.FocusDirection || !Cue.Direction || !HasHorizontalDirection(*Cue.Direction))
	{
		return 1.0;
	}
	if (Dot(*Snapshot.FocusDirection, *Cue.Direction) >= Profile.FocusConeCosine)
	{
		return 1.0 + Profile.FocusInsideBonus * Snapshot.FocusStrength;
	}
	return (std::max)(0.0, 1.0 - Profile.FocusOutsidePenalty * Snapshot.FocusStrength * (1.0 + Snapshot.CognitiveLoad));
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
