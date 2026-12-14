#include "Spatial/SpatialCoverWork.h"
#include "Spatial/SpatialCoverPeek.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialCoverWork::ValidateBoundaries(std::span<const FSpatialBoundary> Input) noexcept
{
	if (Input.size() > BoundaryCapacity)
	{
		return ESpatialStatus::Capacity;
	}
	for (const auto& Edge : Input)
	{
		if (Edge.Id == 0 || Edge.Polygon == 0 || !Edge.Start.IsFinite() || !Edge.End.IsFinite()
			|| (Edge.Start.X == Edge.End.X && Edge.Start.Y == Edge.End.Y) || Edge.Kind > ESpatialBoundaryKind::DropOff)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	Boundaries.resize(Input.size());
	std::copy(Input.begin(), Input.end(), Boundaries.begin());
	std::sort(Boundaries.begin(), Boundaries.end(), [](const auto& A, const auto& B) { return A.Id < B.Id; });
	std::size_t Attempted = 0;
	for (std::size_t Index = 0; Index < Boundaries.size(); ++Index)
	{
		const auto& Edge = Boundaries[Index];
		if (Index != 0 && Boundaries[Index - 1].Id == Edge.Id)
		{
			return ESpatialStatus::InvalidInput;
		}
		if (Edge.Kind == ESpatialBoundaryKind::DropOff)
		{
			continue;
		}
		const double Length = std::hypot(Edge.End.X - Edge.Start.X, Edge.End.Y - Edge.Start.Y);
		if (!std::isfinite(Length) || Length <= 0.0)
		{
			return ESpatialStatus::InvalidInput;
		}
		const double Needed = std::ceil(Length / Config.Spacing);
		if (!std::isfinite(Needed) || Needed > static_cast<double>(Samples.size() - Attempted))
		{
			return ESpatialStatus::Capacity;
		}
		const std::size_t Count = static_cast<std::size_t>(Needed > 0.0 ? Needed : 1.0);
		if (Count > Samples.size() - Attempted)
		{
			return ESpatialStatus::Capacity;
		}
		const FSpatialPoint Normal{-(Edge.End.Y - Edge.Start.Y) / Length, (Edge.End.X - Edge.Start.X) / Length, 0.0};
		for (std::size_t Ordinal = 0; Ordinal < Count; ++Ordinal)
		{
			const double Fraction = (static_cast<double>(Ordinal) + 0.5) / static_cast<double>(Count);
			const FSpatialPoint Position{std::lerp(Edge.Start.X, Edge.End.X, Fraction) + Config.StandOff * Normal.X,
				std::lerp(Edge.Start.Y, Edge.End.Y, Fraction) + Config.StandOff * Normal.Y, std::lerp(Edge.Start.Z, Edge.End.Z, Fraction)};
			if (!Position.IsFinite())
			{
				return ESpatialStatus::InvalidInput;
			}
		}
		Attempted += Count;
	}
	return ESpatialStatus::Ready;
}
void FSpatialCoverWork::NextSample() noexcept
{
	while (EdgeIndex < BoundaryCount)
	{
		const auto& Edge = Boundaries[EdgeIndex];
		if (Edge.Kind == ESpatialBoundaryKind::DropOff)
		{
			++EdgeIndex;
			continue;
		}
		const double DX = Edge.End.X - Edge.Start.X;
		const double DY = Edge.End.Y - Edge.Start.Y;
		const double Length = std::hypot(DX, DY);
		if (EdgeSamples == 0)
		{
			const double Needed = std::ceil(Length / Config.Spacing);
			EdgeSamples = static_cast<std::size_t>(Needed > 0.0 ? Needed : 1.0);
			SampleOrdinal = 0;
		}
		if (SampleOrdinal == EdgeSamples)
		{
			++EdgeIndex;
			EdgeSamples = 0;
			continue;
		}
		const FSpatialPoint Normal{-DY / Length, DX / Length, 0.0};
		const double Fraction = (static_cast<double>(SampleOrdinal) + 0.5) / static_cast<double>(EdgeSamples);
		const FSpatialPoint Position{std::lerp(Edge.Start.X, Edge.End.X, Fraction) + Config.StandOff * Normal.X,
			std::lerp(Edge.Start.Y, Edge.End.Y, Fraction) + Config.StandOff * Normal.Y, std::lerp(Edge.Start.Z, Edge.End.Z, Fraction)};
		CurrentSample = {.Key = {Edge.Id, static_cast<std::uint32_t>(SampleOrdinal)}, .Location = {Position, 0}, .Normal = Normal};
		Phase = ESpatialCoverWorkPhase::ProjectBase;
		SetProjection();
		return;
	}
	if (SampleCount == 0)
	{
		Phase = ESpatialCoverWorkPhase::Complete;
		return;
	}
	BuildBatch();
	Phase = ESpatialCoverWorkPhase::RayBatch;
}
void FSpatialCoverWork::SetProjection() noexcept
{
	const auto& Base = CurrentSample.Location.Position;
	FSpatialPoint Desired = Base;
	if (Phase != ESpatialCoverWorkPhase::ProjectBase)
	{
		constexpr double PeekOffset = 0.6;
		const double Offset = Phase == ESpatialCoverWorkPhase::ProjectLeft ? PeekOffset : -PeekOffset;
		Desired = {Base.X + CurrentSample.Normal.Y * Offset, Base.Y - CurrentSample.Normal.X * Offset, Base.Z};
	}
	constexpr double ProjectionRadius = 0.35;
	Projection = {Desired, ProjectionRadius};
	if (!Desired.IsFinite())
	{
		(void)Abort(ESpatialStatus::InvalidInput);
	}
}
ESpatialStatus FSpatialCoverWork::CheckProjection(const FSpatialNavLocation& Location) const noexcept
{
	if (Location.Polygon == 0 || !Location.Position.IsFinite())
	{
		return ESpatialStatus::Failed;
	}
	const auto& Edge = Boundaries[EdgeIndex];
	const auto& Projected = Location.Position;
	const auto& Position = Projection.Position;
	const auto& Normal = CurrentSample.Normal;
	const double Inset = (Projected.X - Edge.Start.X) * Normal.X + (Projected.Y - Edge.Start.Y) * Normal.Y;
	const double Shift = std::hypot(Projected.X - Position.X, Projected.Y - Position.Y, Projected.Z - Position.Z);
	return Inset > 0.0 && Shift <= Projection.MaxDistance ? ESpatialStatus::Ready : ESpatialStatus::Empty;
}
ESpatialStatus FSpatialCoverWork::AcceptProjectionResult(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision,
	ESpatialStatus Result, const FSpatialNavLocation& Location) noexcept
{
	if (!Matches(Token, Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Phase != ESpatialCoverWorkPhase::ProjectBase && Phase != ESpatialCoverWorkPhase::ProjectLeft
		&& Phase != ESpatialCoverWorkPhase::ProjectRight)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Result == ESpatialStatus::Pending || Result == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}
	if (Result != ESpatialStatus::Ready && Result != ESpatialStatus::Empty)
	{
		return Abort(Result);
	}
	if (Sequence == (std::numeric_limits<std::uint64_t>::max)())
	{
		return ESpatialStatus::Capacity;
	}
	if (Result == ESpatialStatus::Ready)
	{
		Result = CheckProjection(Location);
		if (Result == ESpatialStatus::Failed)
		{
			return Abort(Result);
		}
	}
	++Sequence;
	if (Phase == ESpatialCoverWorkPhase::ProjectBase)
	{
		if (Result == ESpatialStatus::Empty)
		{
			++SampleOrdinal;
			NextSample();
			return ESpatialStatus::Ready;
		}
		CurrentSample.Location = Location;
		Phase = ESpatialCoverWorkPhase::ProjectLeft;
		SetProjection();
		return ESpatialStatus::Ready;
	}
	const std::size_t Side = Phase == ESpatialCoverWorkPhase::ProjectLeft ? 0 : 1;
	if (Result == ESpatialStatus::Ready)
	{
		CurrentSample.Lateral[Side] = Location;
		if (Location.Polygon == CurrentSample.Location.Polygon)
		{
			const auto Peek = Side == 0 ? ESpatialCoverPeek::Left : ESpatialCoverPeek::Right;
			CurrentSample.LateralMask |= static_cast<std::uint8_t>(Peek);
		}
	}
	if (Side == 0)
	{
		Phase = ESpatialCoverWorkPhase::ProjectRight;
		SetProjection();
	}
	else
	{
		Samples[SampleCount++] = CurrentSample;
		++SampleOrdinal;
		NextSample();
	}
	return ESpatialStatus::Ready;
}
}
