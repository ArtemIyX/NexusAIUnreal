#include "Perception/Beliefs/NexusBeliefCoverage.h"
#include "BeliefAdapterTrace.h"
#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "CollisionQueryParams.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
namespace Nexus::Perception
{
AIRuntime::FRuntimeBeliefCoverageFact FNexusBeliefCoverage::Capture(const FBeliefSearchSample& Search,
	const Foliage::FFoliageSnapshot* FoliageSnapshot) noexcept
{
	return CaptureInternal(Search, FoliageSnapshot, nullptr);
}
AIRuntime::FRuntimeBeliefCoverageFact FNexusBeliefCoverage::CaptureInternal(const FBeliefSearchSample& Search,
	const Foliage::FFoliageSnapshot* FoliageSnapshot, FNexusBeliefCoveragePhase* Phase) noexcept
{
	NEXUS_BELIEFS_ADAPTER_SCOPE(NexusBeliefsAdapter_CaptureCoverage);
	constexpr double PointToleranceM = 0.02;
	AIRuntime::FRuntimeBeliefCoverageFact Output;
	Output.Audience = Search.Audience; Output.Evidence = Search.Key; Output.Navigation = Search.Navigation;
	Output.Node = Search.SearchedPoint.Node; Output.Region = Search.SearchedPoint.Region; Output.SampleUs = Search.SampleUs;
	Output.CentreM = Search.SearchedPoint.PositionM; Output.RadiusM = PointToleranceM;
	Output.ExpectedMediaRevision = Search.FoliageRevision; Output.AbsenceClaim = Search.AbsenceClaim;
	if (!IsInGameThread() || Search.World == nullptr || Search.World->IsBeingCleanedUp()
		|| Search.World->GetPhysicsScene() == nullptr || Search.ObserverEyeCm.ContainsNaN() || Search.Audience.Id == 0
		|| Search.Key.Stream == 0 || Search.Key.Epoch == 0 || Search.Navigation.Id == 0 || Search.Navigation.Revision == 0
		|| Search.SearchedPoint.Node == 0 || Search.SearchedPoint.Region == 0) { return Output; }
	constexpr double CentimetresPerMetre = 100.0, BodyProbeHeightCm = 80.0;
	const auto& Point = Search.SearchedPoint.PositionM;
	const FVector Origin = Search.ObserverEyeCm;
	const FVector End = FVector(Point.X, Point.Y, Point.Z) * CentimetresPerMetre + FVector(0, 0, BodyProbeHeightCm);
	if (End.ContainsNaN() || Origin.Equals(End)) { return Output; }
	FBeliefCoverageProbe* Cached = Phase != nullptr ? Phase->GetSlot(Search, Origin, End) : nullptr;
	FBeliefCoverageProbe Probe;
	if (Cached != nullptr && Cached->bIsPopulated && Cached->Origin == Origin && Cached->End == End && Cached->QuerySequence == Search.Key.Sequence)
	{
		++Phase->ReusedProbes; Probe = *Cached;
	}
	else
	{
		Probe = Trace(Search, FoliageSnapshot, Origin, End);
		if (Cached != nullptr) { *Cached = Probe; }
	}
	Output.Solid = Probe.Solid; Output.ActualMediaStatus = Probe.MediaStatus;
	Output.ActualMediaRevision = Probe.MediaRevision;
	Output.ActualMediaSequence = Probe.MediaSequence;
	Output.Transmittance = Probe.Transmittance;
	return Output;
}
FBeliefCoverageProbe FNexusBeliefCoverage::Trace(const FBeliefSearchSample& Search,
	const Foliage::FFoliageSnapshot* FoliageSnapshot, const FVector& Origin, const FVector& End) noexcept
{
	FBeliefCoverageProbe Output;
	Output.Origin = Origin; Output.End = End; Output.QuerySequence = Search.Key.Sequence; Output.bIsPopulated = true;
	const FCollisionQueryParams Parameters(SCENE_QUERY_STAT(NexusBeliefCoverage), false);
	if (Search.World->LineTraceTestByChannel(Origin, End, ECC_Visibility, Parameters))
	{
		Output.Solid = AIRuntime::EBeliefSolidFact::Blocked; return Output;
	}
	Output.Solid = AIRuntime::EBeliefSolidFact::Clear;
	if (FoliageSnapshot == nullptr) { return Output; }
	Output.MediaRevision = FoliageSnapshot->GetRevision();
	if (Search.FoliageRevision == 0 || Output.MediaRevision != Search.FoliageRevision) { return Output; }
	constexpr double MetresPerCentimetre = 0.01;
	const Foliage::FTransmittanceQuery Query{Search.Key.Sequence, Search.FoliageRevision, Search.SampleUs,
		{Origin.X * MetresPerCentimetre, Origin.Y * MetresPerCentimetre, Origin.Z * MetresPerCentimetre},
		{End.X * MetresPerCentimetre, End.Y * MetresPerCentimetre, End.Z * MetresPerCentimetre}};
	const auto Result = Foliage::FFoliageGridMarcher::March(*FoliageSnapshot, Query);
	Output.MediaStatus = Result.Status; Output.MediaRevision = Result.Revision;
	Output.MediaSequence = Result.Sequence; Output.Transmittance = Result.Transmittance;
	if (Result.Sequence != 0 && Result.Sequence != Query.Sequence) { Output.bIsPopulated = false; }
	return Output;
}
}
