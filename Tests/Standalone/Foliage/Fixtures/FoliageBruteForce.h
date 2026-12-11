#pragma once

#include "Foliage/Data/Structs/FoliageSnapshotInput.h"
#include "Foliage/Data/Structs/TransmittanceQuery.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Foliage::Tests
{
class FFoliageBruteForce
{
public:
	[[nodiscard]] static double Depth(const FFoliageSnapshotInput& Input, const FTransmittanceQuery& Query) noexcept
	{
		const FFoliageVector D{Query.To.X - Query.From.X, Query.To.Y - Query.From.Y, Query.To.Z - Query.From.Z};
		double DepthPerLength = 0.0;
		for (const FFoliagePlacement& Instance : Input.Placements)
		{
			for (const FFoliageProfile& Profile : Input.Profiles)
			{
				if (Instance.ProfileKey == Profile.Key)
				{
					DepthPerLength += DepthFraction(Query.From, D, Instance, Profile);
				}
			}
		}
		return std::hypot(D.X, D.Y, D.Z) * DepthPerLength;
	}

private:
	[[nodiscard]] static double Dot(const FFoliageVector& A, const FFoliageVector& B) noexcept
	{
		return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
	}

	[[nodiscard]] static FFoliageVector Normalize(const FFoliageVector& O,
		const FFoliagePlacement& I, const FFoliageProfile& P) noexcept
	{
		return {Dot(O, I.Rotation.X) / (I.Scale.X * P.RadiiMetres.X),
			Dot(O, I.Rotation.Y) / (I.Scale.Y * P.RadiiMetres.Y),
			Dot(O, I.Rotation.Z) / (I.Scale.Z * P.RadiiMetres.Z)};
	}

	[[nodiscard]] static double DepthFraction(const FFoliageVector& From, const FFoliageVector& Delta,
		const FFoliagePlacement& I, const FFoliageProfile& P) noexcept
	{
		const FFoliageVector O = Normalize(
			{From.X - I.CentreMetres.X, From.Y - I.CentreMetres.Y, From.Z - I.CentreMetres.Z}, I, P);
		const FFoliageVector D = Normalize(Delta, I, P);
		const double A = Dot(D, D);
		const double B = 2.0 * Dot(O, D);
		const double C = Dot(O, O) - 1.0;
		const double Discriminant = B * B - 4.0 * A * C;
		if (Discriminant <= 0.0)
		{
			return 0.0;
		}
		const double Root = std::sqrt(Discriminant);
		const double First = std::max(0.0, (-B - Root) / (2.0 * A));
		const double Last = std::min(1.0, (-B + Root) / (2.0 * A));
		if (Last <= First)
		{
			return 0.0;
		}
		const double Height = P.SplitHeightMetres / P.RadiiMetres.Z;
		double Low = O.Z < Height ? Last - First : 0.0;
		if (D.Z != 0.0)
		{
			const double Cut = std::clamp((Height - O.Z) / D.Z, First, Last);
			Low = D.Z > 0.0 ? Cut - First : Last - Cut;
		}
		return (Low * P.SigmaLow + (Last - First - Low) * P.SigmaHigh) * I.DensityMultiplier;
	}
};
}
