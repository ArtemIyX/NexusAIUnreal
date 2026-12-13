#include "Spatial/SpatialExposureRaster.h"
#include "SpatialGridAxis.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <utility>

// Reassociation can discard the compensated crossing terms in Unreal's fast floating-point builds.
#if defined(_MSC_VER) || defined(__clang__)
#pragma float_control(precise, on, push)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math")
#endif

namespace Nexus::Spatial
{
class FSpatialExposureTime
{
public:
	// Keep positive endpoint intervals representable until after coverage has been classified.
	static constexpr double Scale = 0x1p42;
	static_assert(Scale > 2.0 * FSpatialExposureRaster::MaxCoordinate);

	[[nodiscard]] static FSpatialExposureTime Subtract(double Left, double Right) noexcept;
	[[nodiscard]] static FSpatialExposureTime FromAxisRatio(FSpatialExposureTime Offset, FSpatialExposureTime Delta) noexcept;
	[[nodiscard]] double DifferenceFrom(FSpatialExposureTime Earlier) const noexcept;
	[[nodiscard]] std::partial_ordering operator<=>(const FSpatialExposureTime&) const noexcept = default;

	double High = 0.0;
	double Low = 0.0;
};

FSpatialExposureTime FSpatialExposureTime::Subtract(double Left, double Right) noexcept
{
	const double Difference = Left - Right;
	const double RecoveredRight = Left - Difference;
	const double RecoveredLeft = Difference + RecoveredRight;
	return {Difference, (Left - RecoveredLeft) + (RecoveredRight - Right)};
}

FSpatialExposureTime FSpatialExposureTime::FromAxisRatio(FSpatialExposureTime Offset, FSpatialExposureTime Delta) noexcept
{
	const double ScaledHigh = Offset.High * Scale;
	const double ScaledLow = Offset.Low * Scale;
	const double Quotient = ScaledHigh / Delta.High;
	const double Residual = std::fma(-Quotient, Delta.High, ScaledHigh) + std::fma(-Quotient, Delta.Low, ScaledLow);
	const double Correction = Residual / Delta.High;
	const double Rounded = Quotient + Correction;
	return {Rounded, (Quotient - Rounded) + Correction};
}

double FSpatialExposureTime::DifferenceFrom(FSpatialExposureTime Earlier) const noexcept
{
	return (High - Earlier.High) + (Low - Earlier.Low);
}

class FSpatialExposureAxis
{
public:
	FSpatialExposureAxis(const FSpatialGridAxis& InGrid, double InStart, double InEnd) noexcept
		: Grid(InGrid), Start(InStart), End(InEnd), Delta(FSpatialExposureTime::Subtract(End, Start))
	{
	}

	[[nodiscard]] FSpatialExposureTime Crossing(std::size_t Index) const noexcept;
	[[nodiscard]] std::size_t Find(FSpatialExposureTime Low, FSpatialExposureTime High) const noexcept;
	[[nodiscard]] bool IsStationary() const noexcept { return Start == End; }
	[[nodiscard]] std::size_t Extent() const noexcept { return Grid.Extent; }

private:
	[[nodiscard]] bool IsAboveBoundary(std::size_t Index, FSpatialExposureTime Low, FSpatialExposureTime High) const noexcept;

	FSpatialGridAxis Grid;
	double Start;
	double End;
	FSpatialExposureTime Delta;
};

FSpatialExposureTime FSpatialExposureAxis::Crossing(std::size_t Index) const noexcept
{
	const double Boundary = Grid.Boundary(Index);
	if (Start < End ? Boundary <= Start : Boundary >= Start)
	{
		return {};
	}
	if (Start < End ? Boundary >= End : Boundary <= End)
	{
		return {FSpatialExposureTime::Scale, 0.0};
	}
	// A rounded quotient alone can merge distinct X and Y crossings at a near-corner.
	return FSpatialExposureTime::FromAxisRatio(FSpatialExposureTime::Subtract(Boundary, Start), Delta);
}

bool FSpatialExposureAxis::IsAboveBoundary(
	std::size_t Index, FSpatialExposureTime Low, FSpatialExposureTime High) const noexcept
{
	const FSpatialExposureTime Time = Crossing(Index);
	return Start < End ? Time <= Low : Time >= High;
}

std::size_t FSpatialExposureAxis::Find(FSpatialExposureTime Low, FSpatialExposureTime High) const noexcept
{
	if (IsStationary())
	{
		return Grid.Find(Start);
	}
	if (!IsAboveBoundary(0, Low, High) || IsAboveBoundary(Grid.Extent, Low, High))
	{
		return Grid.Extent;
	}
	std::size_t First = 0;
	std::size_t Last = Grid.Extent;
	while (Last - First > 1)
	{
		const std::size_t Middle = First + (Last - First) / 2;
		if (IsAboveBoundary(Middle, Low, High))
		{
			First = Middle;
		}
		else
		{
			Last = Middle;
		}
	}
	return First;
}

class FSpatialExposureCrossings
{
public:
	void AddAxis(const FSpatialExposureAxis& Axis) noexcept;
	[[nodiscard]] std::span<const FSpatialExposureTime> Sort() noexcept;

private:
	static constexpr std::size_t MaxCrossings = 2 * (FSpatialExposureRaster::MaxAxis + 1) + 2;
	static constexpr FSpatialExposureTime SegmentStart{};
	static constexpr FSpatialExposureTime SegmentMidpoint{0.5 * FSpatialExposureTime::Scale, 0.0};
	std::array<FSpatialExposureTime, MaxCrossings> Crossings{SegmentStart, SegmentMidpoint};
	std::size_t Count = 2;
};

void FSpatialExposureCrossings::AddAxis(const FSpatialExposureAxis& Axis) noexcept
{
	if (Axis.IsStationary())
	{
		return;
	}
	for (std::size_t Index = 0; Index <= Axis.Extent(); ++Index)
	{
		const FSpatialExposureTime T = Axis.Crossing(Index);
		if (T > SegmentStart && T < SegmentMidpoint)
		{
			Crossings[Count++] = T;
		}
	}
}

std::span<const FSpatialExposureTime> FSpatialExposureCrossings::Sort() noexcept
{
	const std::span<FSpatialExposureTime> Breakpoints = std::span{Crossings}.first(Count);
	std::ranges::sort(Breakpoints);
	return Breakpoints;
}

FSpatialExposureRaster::FSpatialExposureRaster(FConstructionToken) noexcept
{
}

std::size_t FSpatialExposureRaster::GetRetainedStorageBytes() const noexcept
{
	return RuntimeSupport::SharedAllocationSize<FSpatialExposureRaster>() + Cells.capacity() * sizeof(FSpatialExposureCell);
}

ESpatialStatus FSpatialExposureRaster::Build(const FSpatialRevision& Revision, const FSpatialExposureGrid& InGrid,
	std::span<const FSpatialExposureCell> Input, FSpatialExposureLease& Out) noexcept
{
	constexpr double MinCellSize = 0.125;
	constexpr double MaxCellSize = 64.0;
	if (!Revision.IsValid() || InGrid.Width == 0 || InGrid.Height == 0
		|| !(InGrid.CellSize >= MinCellSize && InGrid.CellSize <= MaxCellSize)
		|| !(InGrid.OriginX >= -MaxCoordinate && InGrid.OriginX + InGrid.Width * InGrid.CellSize <= MaxCoordinate)
		|| !(InGrid.OriginY >= -MaxCoordinate && InGrid.OriginY + InGrid.Height * InGrid.CellSize <= MaxCoordinate))
	{
		return ESpatialStatus::InvalidInput;
	}
	const std::size_t Count = static_cast<std::size_t>(InGrid.Width) * InGrid.Height;
	if (InGrid.Width > MaxAxis || InGrid.Height > MaxAxis || Count > MaxCells
		|| Count > (MaxBytes - sizeof(FSpatialExposureRaster)) / sizeof(FSpatialExposureCell))
	{
		return ESpatialStatus::Capacity;
	}
	if (Input.size() != Count)
	{
		return ESpatialStatus::InvalidInput;
	}
	for (const FSpatialExposureCell& Cell : Input)
	{
		if (!(Cell.Exposure >= 0.0F && Cell.Exposure <= 1.0F))
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	RuntimeSupport::TShared<FSpatialExposureRaster> Candidate = RuntimeSupport::TryMakeShared<FSpatialExposureRaster>(FConstructionToken{});
	if (!Candidate || !Candidate->Cells.TryAssign(Input.begin(), Input.end()))
	{
		return ESpatialStatus::AllocationFailure;
	}
	Candidate->Source = Revision;
	Candidate->Grid = InGrid;
	for (FSpatialExposureCell& Cell : Candidate->Cells)
	{
		Cell.Exposure = Cell.bHasExposure && Cell.Exposure != 0.0F ? Cell.Exposure : 0.0F;
	}
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}

bool FSpatialExposureRaster::Fits(const FSpatialPoint& Point) noexcept
{
	return std::abs(Point.X) <= MaxCoordinate && std::abs(Point.Y) <= MaxCoordinate && std::abs(Point.Z) <= MaxCoordinate;
}

double FSpatialExposureRaster::Measure(const FSpatialPoint& Start, const FSpatialPoint& End,
	ESpatialExposureCoverage& Coverage) const noexcept
{
	if (!Fits(Start) || !Fits(End))
	{
		Coverage = ESpatialExposureCoverage::Incomplete;
		return 1.0;
	}
	Coverage = ESpatialExposureCoverage::Complete;
	if (Start == End)
	{
		return 0.0;
	}
	// Parameterize each half from its nearer endpoint so crossings near either end retain their offsets.
	const double FromStart = MeasureHalf(Start, End, Coverage);
	const double FromEnd = MeasureHalf(End, Start, Coverage);
	return std::clamp((FromStart + FromEnd) / FSpatialExposureTime::Scale, 0.0, 1.0);
}

double FSpatialExposureRaster::MeasureHalf(const FSpatialPoint& Start, const FSpatialPoint& End,
	ESpatialExposureCoverage& Coverage) const noexcept
{
	const FSpatialExposureAxis X({Grid.OriginX, Grid.CellSize, Grid.Width}, Start.X, End.X);
	const FSpatialExposureAxis Y({Grid.OriginY, Grid.CellSize, Grid.Height}, Start.Y, End.Y);
	FSpatialExposureCrossings Crossings;
	Crossings.AddAxis(X);
	Crossings.AddAxis(Y);
	const std::span<const FSpatialExposureTime> Breakpoints = Crossings.Sort();
	double Weighted = 0.0;
	for (std::size_t Index = 1; Index < Breakpoints.size(); ++Index)
	{
		const FSpatialExposureTime Low = Breakpoints[Index - 1];
		const FSpatialExposureTime High = Breakpoints[Index];
		const double Interval = High.DifferenceFrom(Low);
		if (!(Interval > 0.0))
		{
			continue;
		}
		const std::size_t Column = X.Find(Low, High);
		const std::size_t Row = Y.Find(Low, High);
		const FSpatialExposureCell* Cell = Column < Grid.Width && Row < Grid.Height ? &Cells[Row * Grid.Width + Column] : nullptr;
		if (!Cell || !Cell->bHasExposure)
		{
			Coverage = ESpatialExposureCoverage::Incomplete;
			Weighted += Interval;
		}
		else
		{
			Weighted += Interval * Cell->Exposure;
		}
	}
	return Weighted;
}
}

#if defined(_MSC_VER) || defined(__clang__)
#pragma float_control(pop)
#elif defined(__GNUC__)
#pragma GCC pop_options
#endif
