#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include <cmath>

using namespace Nexus::Spatial;

class FSpatialPreviewInputCoordinates
{
public:
	[[nodiscard]] static FSpatialPoint ToMetres(const FVector& Point)
	{
		constexpr double Scale = FSpatialUnrealCoordinates::CentimetersPerMetre;
		return {Point.X / Scale, Point.Y / Scale, Point.Z / Scale};
	}
};

ESpatialStatus ANexusSpatialQueryPreview::PrepareContext(const FTransform& Transform)
{
	Context = {};
	const FSpatialPoint Origin = FSpatialPreviewInputCoordinates::ToMetres(Transform.GetLocation());
	if (Transform.ContainsNaN() || !Transform.GetRotation().IsNormalized() || !FSpatialUnrealCoordinates::Fits(Origin))
	{
		return ESpatialStatus::InvalidInput;
	}
	Context.Origin.Position = Origin;
	if (Mode == ESpatialPreviewMode::Overwatch)
	{
		return PrepareOverwatchContext(Transform);
	}
	if (!IsValid(Query))
	{
		return ESpatialStatus::Unavailable;
	}
	const FSpatialPoint Offset = FSpatialPreviewInputCoordinates::ToMetres(TargetOffset);
	Context.Target = FSpatialPreviewInputCoordinates::ToMetres(Transform.TransformPositionNoScale(TargetOffset));
	if (!FSpatialUnrealCoordinates::Fits(Offset) || !FSpatialUnrealCoordinates::Fits(Context.Target))
	{
		return ESpatialStatus::InvalidInput;
	}
	return Query->CookAuthoring(WaitingDefinition);
}

ESpatialStatus ANexusSpatialQueryPreview::PrepareOverwatchContext(const FTransform& Transform)
{
	const std::size_t Count = static_cast<std::size_t>(ObservationSamples.Num());
	if (Count == 0 || Count > CapturedSamples.size())
	{
		return ESpatialStatus::InvalidInput;
	}
	double TotalWeight = 0.0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const FSpatialPreviewObservationSample& Sample = ObservationSamples[static_cast<int32>(Index)];
		const FSpatialPoint Offset = FSpatialPreviewInputCoordinates::ToMetres(Sample.Offset);
		const FSpatialPoint Aim = FSpatialPreviewInputCoordinates::ToMetres(Transform.TransformPositionNoScale(Sample.Offset));
		if (!FSpatialUnrealCoordinates::Fits(Offset) || !FSpatialUnrealCoordinates::Fits(Aim)
			|| !std::isfinite(Sample.Weight) || Sample.Weight <= 0.0)
		{
			return ESpatialStatus::InvalidInput;
		}
		CapturedSamples[Index] = {Aim, Sample.Weight};
		TotalWeight += Sample.Weight;
	}
	if (!std::isfinite(TotalWeight))
	{
		return ESpatialStatus::InvalidInput;
	}
	Context.Overwatch.emplace();
	FSpatialOverwatchDefinition& Definition = Context.Overwatch->Definition;
	constexpr std::uint64_t OverwatchPreviewDefinitionId = 1;
	Definition.Id = OverwatchPreviewDefinitionId;
	Definition.Radius = OverwatchRadius;
	Definition.EyeHeight = OverwatchEyeHeight;
	Definition.MinVisibleFraction = MinVisibleFraction;
	Context.Overwatch->Samples = std::span{CapturedSamples}.first(Count);
	return Definition.IsValid() ? ESpatialStatus::Ready : ESpatialStatus::InvalidInput;
}
