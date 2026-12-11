#include "FoliageWorldAdapter.h"
#include "CoreGlobals.h"
#include <algorithm>
#include <limits>

namespace Nexus::Foliage
{
EFoliageBuildStatus FFoliageWorldAdapter::Prepare(
	const FGridTransmittanceConfig& Provider, const FFoliageGridConfig& Grid)
{
	if (!IsInGameThread())
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	const EFoliageBuildStatus Status = Port.Prepare(Provider);
	if (Status == EFoliageBuildStatus::Ready)
	{
		Config = Grid;
		Revision = 0;
		bIsPrepared = true;
	}
	return Status;
}

FFoliageVector FFoliageWorldAdapter::ToMetres(const FVector& P) noexcept
{
	return {P.X * MetresPerCentimetre, P.Y * MetresPerCentimetre, P.Z * MetresPerCentimetre};
}

FFoliageVector FFoliageWorldAdapter::ToVector(const FVector& V) noexcept
{
	return {V.X, V.Y, V.Z};
}

bool FFoliageWorldAdapter::ExtractPlacements(const FFoliageWorldPublication& W, TArray<FFoliagePlacement>& Placements)
{
	Placements.Reserve(static_cast<int32>(W.Cooked->Placements.size()) + W.WorldPlacements.Num());
	for (const FFoliagePlacement& Placement : W.Cooked->Placements)
	{
		Placements.Add(Placement);
	}
	for (const FFoliageWorldPlacement& Placement : W.WorldPlacements)
	{
		const FQuat R = Placement.Transform.GetRotation();
		if (!Placement.Transform.IsValid() || !R.IsNormalized())
		{
			return false;
		}
		Placements.Add({Placement.Key, Placement.ProfileKey, ToMetres(Placement.Transform.GetLocation()),
			ToVector(Placement.Transform.GetScale3D()),
			{ToVector(R.GetAxisX()), ToVector(R.GetAxisY()), ToVector(R.GetAxisZ())}, Placement.DensityMultiplier});
	}
	return true;
}

bool FFoliageWorldAdapter::ExtractMedia(const FFoliageWorldPublication& W, TArray<FFoliageMedium>& Media)
{
	Media.Reserve(W.SmokeAndGas.Num());
	for (const FFoliageWorldMedium& Field : W.SmokeAndGas)
	{
		if (!Field.BoundsCentimetres.IsValid)
		{
			return false;
		}
		Media.Add(
			{Field.Key, ToMetres(Field.BoundsCentimetres.Min), ToMetres(Field.BoundsCentimetres.Max), Field.Sigma});
	}
	return true;
}

FFoliageSnapshotInput FFoliageWorldAdapter::MakeInput(
	const FFoliageWorldPublication& W, const TArray<FFoliagePlacement>& Placements, const TArray<FFoliageMedium>& Media)
{
	FFoliageSnapshotInput Input = FFoliageSnapshotInput::FromCooked(*W.Cooked, W.Revision);
	Input.Placements = std::span(Placements.GetData(), static_cast<std::size_t>(Placements.Num()));
	Input.Environment = {W.FogSigma, W.FogBaseHeightCentimetres * MetresPerCentimetre, W.FogFalloffPerMetre,
		std::span(Media.GetData(), static_cast<std::size_t>(Media.Num()))};
	Input.DefaultRegionalSigma = W.DefaultRegionalSigma;
	return Input;
}

EFoliageBuildStatus FFoliageWorldAdapter::Publish(const FFoliageWorldPublication& W)
{
	if (!IsInGameThread() || !bIsPrepared || W.Cooked == nullptr || W.Revision <= Revision)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	const std::size_t CookedCount = W.Cooked->Placements.size();
	const std::size_t HostCount = static_cast<std::size_t>(W.WorldPlacements.Num());
	constexpr std::size_t MaxArray = static_cast<std::size_t>((std::numeric_limits<int32>::max)());
	const std::size_t Limit = std::min(Config.MaxInstances, MaxArray);
	if (CookedCount > Limit || HostCount > Limit - CookedCount
		|| static_cast<std::size_t>(W.SmokeAndGas.Num()) > Config.MaxMedia)
	{
		return EFoliageBuildStatus::Capacity;
	}
	TArray<FFoliagePlacement> Placements;
	TArray<FFoliageMedium> Media;
	if (!ExtractPlacements(W, Placements) || !ExtractMedia(W, Media))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	std::shared_ptr<const FFoliageSnapshot> Snapshot;
	const EFoliageBuildStatus Built = FFoliageSnapshot::Build(MakeInput(W, Placements, Media), Config, Snapshot);
	if (Built != EFoliageBuildStatus::Ready)
	{
		return Built;
	}
	const EFoliageBuildStatus Status = Port.Publish(Snapshot);
	if (Status == EFoliageBuildStatus::Ready)
	{
		Revision = W.Revision;
	}
	return Status;
}
}
