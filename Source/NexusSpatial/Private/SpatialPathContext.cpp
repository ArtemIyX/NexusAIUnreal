#include "Spatial/SpatialPathContext.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
FSpatialPathProfile FSpatialPathProfile::MinExposure(float Weight) noexcept
{
	FSpatialPathProfile Profile;
	Profile.ExposureWeight = Weight;
	return Profile;
}

bool FSpatialPathProfile::IsValid() const noexcept
{
	if (!(MinFactor >= MinAreaFactor && MinFactor <= MaxAreaFactor
		&& ExposureWeight >= 0.0F && ExposureWeight <= MaxExposureWeight))
	{
		return false;
	}
	for (std::size_t Area = 0; Area < AreaFactors.size(); ++Area)
	{
		const float Factor = AreaFactors[Area];
		const float Lower = Allows(static_cast<std::uint8_t>(Area)) ? MinFactor : MinAreaFactor;
		if (!(Factor >= Lower && Factor <= MaxAreaFactor))
		{
			return false;
		}
	}
	return true;
}

ESpatialStatus FSpatialPathContext::ValidateSource(const FSpatialRevision& Revision) const noexcept
{
	if (!Revision.IsValid() || !Profile.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	return Exposure && Exposure->GetSource() != Revision ? ESpatialStatus::StaleRevision : ESpatialStatus::Ready;
}

bool FSpatialPathContext::Matches(const FSpatialPathContext& Other) const noexcept
{
	return Exposure.get() == Other.Exposure.get() && Profile == Other.Profile;
}

FSpatialPathResult FSpatialPathContext::Measure(const FSpatialPathSegment& Segment) const noexcept
{
	if (!Profile.Allows(Segment.StartArea) || !Profile.Allows(Segment.EndArea)
		|| !FSpatialExposureRaster::Fits(Segment.Start) || !FSpatialExposureRaster::Fits(Segment.End))
	{
		return {};
	}
	const float StartFactor = Profile.AreaFactors[Segment.StartArea];
	const float EndFactor = Profile.AreaFactors[Segment.EndArea];
	if (!(Profile.MinFactor >= FSpatialPathProfile::MinAreaFactor
		&& StartFactor >= Profile.MinFactor && StartFactor <= FSpatialPathProfile::MaxAreaFactor
		&& EndFactor >= Profile.MinFactor && EndFactor <= FSpatialPathProfile::MaxAreaFactor
		&& Profile.ExposureWeight >= 0.0F && Profile.ExposureWeight <= FSpatialPathProfile::MaxExposureWeight))
	{
		return {};
	}
	FSpatialPathResult Result;
	Result.Distance = std::hypot(Segment.End.X - Segment.Start.X, Segment.End.Y - Segment.Start.Y, Segment.End.Z - Segment.Start.Z);
	const double BaseFactor = (static_cast<double>(StartFactor) + EndFactor) * 0.5;
	if (Exposure)
	{
		Result.IntegratedExposure = Result.Distance * Exposure->Measure(Segment.Start, Segment.End, Result.ExposureCoverage);
	}
	Result.Cost = Result.Distance * BaseFactor + Result.IntegratedExposure * Profile.ExposureWeight;
	Result.bIsReachable = std::isfinite(Result.Cost) && Result.Cost >= 0.0;
	return Result;
}

void FSpatialPathResult::Append(const FSpatialPathResult& Next, double MinFactor) noexcept
{
	Distance += Next.Distance;
	Cost = (std::max)(Cost + Next.Cost, Distance * MinFactor);
	IntegratedExposure += Next.IntegratedExposure;
	bIsReachable = bIsReachable && Next.bIsReachable;
	ExposureCoverage = (std::max)(ExposureCoverage, Next.ExposureCoverage);
}
}
