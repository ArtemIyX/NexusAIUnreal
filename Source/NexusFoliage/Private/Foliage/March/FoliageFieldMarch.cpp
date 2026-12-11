#include "March/FoliageFieldMarch.h"
#include "Geometry/FoliageIntersections.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Foliage
{
FFoliageFieldMarch::FFoliageFieldMarch(const FFoliageSnapshotStorage& Storage, const FFoliageSegment& Segment,
	const FFoliageMarchConfig& Config, FTransmittanceResult& Result) noexcept
	: Storage(Storage), Segment(Segment), Config(Config), Result(Result)
{
}

bool FFoliageFieldMarch::TakeSample() noexcept
{
	if (Result.Work.FieldSamples == Config.Budget.FieldSamples)
	{
		Result.Status = ETransmittanceStatus::Capacity;
		return false;
	}
	++Result.Work.FieldSamples;
	return true;
}

bool FFoliageFieldMarch::RunFog() noexcept
{
	if (Storage.FogSigma == 0.0)
	{
		return true;
	}
	const double Count = std::ceil(Segment.Length / Config.FogStepMetres);
	if (!(Count < static_cast<double>(std::numeric_limits<std::uint64_t>::max()))
		|| Count > static_cast<double>(Config.Budget.FieldSamples))
	{
		Result.Status = ETransmittanceStatus::Capacity;
		return false;
	}
	const std::uint64_t Samples = std::max(std::uint64_t{1}, static_cast<std::uint64_t>(Count));
	const double Step = 1.0 / static_cast<double>(Samples);
	const double Path = Segment.Length * Step;
	for (std::uint64_t Index = 0; Index < Samples; ++Index)
	{
		if (!TakeSample())
		{
			return false;
		}
		const double T = (static_cast<double>(Index) + 0.5) * Step;
		const double Height = Segment.From.Z + T * Segment.Delta.Z;
		const double Falloff = std::max(0.0, Height - Storage.FogBase) * Storage.FogFalloff;
		Result.OpticalDepth += Storage.FogSigma * (Path * std::exp(-Falloff));
	}
	return true;
}

bool FFoliageFieldMarch::Run() noexcept
{
	if (!RunFog())
	{
		return false;
	}
	for (const FFoliageMedium& Medium : Storage.Media)
	{
		if (!TakeSample())
		{
			return false;
		}
		Result.OpticalDepth += FFoliageIntersections::MediumDepth(Medium, Segment);
	}
	return true;
}
}
