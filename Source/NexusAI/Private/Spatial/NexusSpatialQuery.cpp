#include "Spatial/NexusSpatialQuery.h"
#include "UObject/ObjectSaveContext.h"

using namespace Nexus::Spatial;

DEFINE_LOG_CATEGORY_STATIC(LogNexusSpatialQueryAsset, Log, All);

void UNexusSpatialQuery::PreSave(FObjectPreSaveContext SaveContext)
{
#if WITH_EDITOR
	const ESpatialStatus Status = RecookAuthoring();
	if (Status != ESpatialStatus::Ready)
	{
		if (SaveContext.IsCooking())
		{
			UE_LOG(LogNexusSpatialQueryAsset, Error, TEXT("%s cannot cook spatial query (status %u)."),
				*GetPathName(), static_cast<unsigned>(Status));
		}
		else
		{
			UE_LOG(LogNexusSpatialQueryAsset, Warning, TEXT("%s kept its previous spatial query revision (status %u)."),
				*GetPathName(), static_cast<unsigned>(Status));
		}
	}
#endif
	Super::PreSave(SaveContext);
}

ESpatialStatus UNexusSpatialQuery::InstallCooked(TConstArrayView<uint8> Bytes)
{
	const std::span<const uint8> Input{Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())};
	return FSpatialCookedQuery::Decode(std::as_bytes(Input), Active);
}

#if WITH_EDITOR
ESpatialStatus UNexusSpatialQuery::RecookAuthoring()
{
	return CookAuthoring(Active);
}

ESpatialStatus UNexusSpatialQuery::CookAuthoring(FSpatialCookedQueryLease& Out) const
{
	if (QueryId <= 0 || (Kind != ENexusSpatialQueryKind::FindCover && Kind != ENexusSpatialQueryKind::FindFiringPosition)
		|| CandidateLimit <= 0 || ResultLimit <= 0 || TopK <= 0 || RayLimit <= 0 || SearchNodeLimit <= 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialQueryDefinition Definition;
	Definition.Id = static_cast<std::uint64_t>(QueryId);
	Definition.Kind = Kind == ENexusSpatialQueryKind::FindCover ? ESpatialQueryKind::FindCover : ESpatialQueryKind::FindFiringPosition;
	Definition.Radius = Radius;
	Definition.MaxPathCost = MaxPathCost;
	Definition.MinCoverage = MinCoverage;
	Definition.Weights = {CoverageWeight, ProtectionWeight, ProximityWeight, PathWeight, FiringPoseWeight};
	Definition.CandidateLimit = static_cast<std::size_t>(CandidateLimit);
	Definition.ResultLimit = static_cast<std::size_t>(ResultLimit);
	Definition.TopK = static_cast<std::size_t>(TopK);
	Definition.RayLimit = static_cast<std::size_t>(RayLimit);
	Definition.SearchNodeLimit = static_cast<std::size_t>(SearchNodeLimit);
	Definition.bAllowsNavFallback = bAllowsNavFallback;
	return FSpatialCookedQuery::Cook(Definition, Out);
}
#endif
