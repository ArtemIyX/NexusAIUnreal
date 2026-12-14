#include "Perception/Beliefs/NexusBeliefCoverage.h"

#include "BeliefHostTrace.h"

#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "CollisionQueryParams.h"
#include "CoreGlobals.h"
#include "Engine/World.h"

namespace Nexus::Perception
{
Beliefs::FBeliefCoverageSample FNexusBeliefCoverage::Capture(
	const FBeliefSearchSample& Search, const Foliage::FFoliageSnapshot* const FoliageSnapshot) noexcept
{
	return CaptureInternal(Search, FoliageSnapshot, nullptr);
}

Beliefs::FBeliefCoverageSample FNexusBeliefCoverage::CaptureInternal(const FBeliefSearchSample& Search,
	const Foliage::FFoliageSnapshot* const FoliageSnapshot, FNexusBeliefCoveragePhase* const Phase) noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_CaptureCoverage);
	using Beliefs::EBeliefCoverageKind;
	constexpr double PointToleranceM = 0.02;
	Beliefs::FBeliefCoverageSample Output{Search.Audience, Search.Key, Search.NavigationRevision,
		Search.SearchedPoint.Node, Search.SearchedPoint.Region, Search.SampleUs, Search.SearchedPoint.PositionM,
		PointToleranceM};
	if (!IsInGameThread() || Search.World == nullptr || Search.World->IsBeingCleanedUp()
		|| Search.World->GetPhysicsScene() == nullptr || Search.ObserverEyeCm.ContainsNaN() || Search.Audience == 0
		|| Search.Key.Stream == 0 || Search.Key.Epoch == 0 || Search.NavigationRevision == 0
		|| Search.SearchedPoint.Node == 0 || Search.SearchedPoint.Region == 0)
	{
		return Output;
	}

	constexpr double CentimetresPerMetre = 100.0;
	constexpr double BodyProbeHeightCm = 80.0;
	const Beliefs::FBeliefVector& Point = Search.SearchedPoint.PositionM;
	const FVector Origin = Search.ObserverEyeCm;
	const FVector End = FVector(Point.X, Point.Y, Point.Z) * CentimetresPerMetre + FVector(0, 0, BodyProbeHeightCm);
	if (End.ContainsNaN() || Origin.Equals(End))
	{
		return Output;
	}
	FBeliefCoverageProbe* const Cached = Phase != nullptr ? Phase->GetSlot(Search, Origin, End) : nullptr;
	FBeliefCoverageProbe Probe;
	if (Cached != nullptr && Cached->bIsPopulated && Cached->Origin == Origin && Cached->End == End)
	{
		++Phase->ReusedProbes;
		Probe = *Cached;
	}
	else
	{
		Probe = Trace(Search, FoliageSnapshot, Origin, End);
		if (Cached != nullptr)
		{
			*Cached = Probe;
		}
	}
	Output.Kind = Probe.Kind == EBeliefCoverageKind::Observed && Search.bHasConfirmedAbsence
					? EBeliefCoverageKind::ConfirmedEmpty
					: Probe.Kind;
	Output.Strength = Probe.Strength;
	return Output;
}

FBeliefCoverageProbe FNexusBeliefCoverage::Trace(const FBeliefSearchSample& Search,
	const Foliage::FFoliageSnapshot* const FoliageSnapshot, const FVector& Origin, const FVector& End) noexcept
{
	using Beliefs::EBeliefCoverageKind;
	FBeliefCoverageProbe Output{Origin, End, 0.0, EBeliefCoverageKind::Unknown, true};
	constexpr double MetresPerCentimetre = 0.01;
	const FCollisionQueryParams Parameters(SCENE_QUERY_STAT(NexusBeliefCoverage), false);
	if (Search.World->LineTraceTestByChannel(Origin, End, ECC_Visibility, Parameters))
	{
		Output.Kind = EBeliefCoverageKind::Occluded;
		return Output;
	}
	if (FoliageSnapshot == nullptr || Search.FoliageRevision == 0
		|| FoliageSnapshot->GetRevision() != Search.FoliageRevision)
	{
		return Output;
	}
	const Foliage::FTransmittanceQuery Query{Search.Key.Sequence, Search.FoliageRevision, Search.SampleUs,
		{Origin.X * MetresPerCentimetre, Origin.Y * MetresPerCentimetre, Origin.Z * MetresPerCentimetre},
		{End.X * MetresPerCentimetre, End.Y * MetresPerCentimetre, End.Z * MetresPerCentimetre}};
	const Foliage::FTransmittanceResult Result = Foliage::FFoliageGridMarcher::March(*FoliageSnapshot, Query);
	constexpr double MinimumTransmission = 0.35;
	if (Result.Status != Foliage::ETransmittanceStatus::Exact || Result.Revision != Search.FoliageRevision
		|| Result.Sequence != Query.Sequence
		|| !(Result.Transmittance >= MinimumTransmission && Result.Transmittance <= 1.0))
	{
		return Output;
	}
	Output.Kind = EBeliefCoverageKind::Observed;
	Output.Strength = Result.Transmittance;
	return Output;
}
}
