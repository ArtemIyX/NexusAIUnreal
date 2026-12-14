#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeSpatialQueryWire.h"

namespace Nexus::AIRuntime
{
namespace
{
void QueryKey(QueryWire::FWriter& W, const Spatial::FSpatialQueryKey& Value) noexcept
{
	W.bValid = W.bValid && Value.Source <= Spatial::ESpatialQuerySource::TerrainCrest;
	W.Put(static_cast<std::uint8_t>(Value.Source), 1); QueryWire::CoverKey(W, Value.Point);
}
Spatial::FSpatialQueryKey QueryKey(QueryWire::FReader& R) noexcept
{
	Spatial::FSpatialQueryKey Value;
	Value.Source = static_cast<Spatial::ESpatialQuerySource>(R.Get(1)); Value.Point = QueryWire::CoverKey(R);
	if (Value.Source > Spatial::ESpatialQuerySource::TerrainCrest) { R.bValid = false; }
	return Value;
}
bool PathValues(double Cost, double Distance, double ExposureValue, Spatial::ESpatialExposureCoverage Coverage) noexcept
{
	return QueryWire::ValidPath({Cost, true, Distance, ExposureValue, Coverage});
}
void Row(QueryWire::FWriter& W, const Spatial::FSpatialQueryRow& Value) noexcept
{
	W.bValid = W.bValid && Value.Pose <= Spatial::ESpatialQueryPose::Upright && Value.VisibleFraction >= 0 && Value.VisibleFraction <= 1
		&& PathValues(Value.PathCost, Value.PathDistance, Value.PathExposure, Value.PathExposureCoverage);
	QueryKey(W, Value.Key); QueryWire::Location(W, Value.Location); W.Point(Value.Eye); W.Put(static_cast<std::uint8_t>(Value.Pose), 1);
	W.Real(Value.Score); W.Real(Value.PathCost); W.Real(Value.PathDistance); W.Real(Value.PathExposure);
	W.Put(static_cast<std::uint8_t>(Value.PathExposureCoverage), 1); W.Real(Value.VisibleFraction);
}
Spatial::FSpatialQueryRow Row(QueryWire::FReader& R) noexcept
{
	Spatial::FSpatialQueryRow Value;
	Value.Key = QueryKey(R); Value.Location = QueryWire::Location(R); Value.Eye = R.Point(); Value.Pose = static_cast<Spatial::ESpatialQueryPose>(R.Get(1));
	Value.Score = R.Real(); Value.PathCost = R.Real(); Value.PathDistance = R.Real(); Value.PathExposure = R.Real();
	Value.PathExposureCoverage = static_cast<Spatial::ESpatialExposureCoverage>(R.Get(1)); Value.VisibleFraction = R.Real();
	return Value;
}
void Candidate(QueryWire::FWriter& W, const Spatial::FSpatialQueryCandidateDiagnostic& Value) noexcept
{
	W.bValid = W.bValid && Value.Disposition <= Spatial::ESpatialQueryDisposition::BelowVisibility
		&& Value.VisibleFraction >= 0 && Value.VisibleFraction <= 1
		&& PathValues(Value.PathCost, Value.PathDistance, Value.PathExposure, Value.PathExposureCoverage);
	QueryKey(W, Value.Key); QueryWire::Location(W, Value.Location); W.Put(static_cast<std::uint8_t>(Value.Disposition), 1);
	W.Real(Value.UpperBound); W.Real(Value.Score); W.Real(Value.PathCost); W.Real(Value.PathDistance); W.Real(Value.PathExposure);
	W.Put(static_cast<std::uint8_t>(Value.PathExposureCoverage), 1); W.Real(Value.VisibleFraction); W.Put(Value.CoincidentSampleMask, 1);
}
Spatial::FSpatialQueryCandidateDiagnostic Candidate(QueryWire::FReader& R) noexcept
{
	Spatial::FSpatialQueryCandidateDiagnostic Value;
	Value.Key = QueryKey(R); Value.Location = QueryWire::Location(R); Value.Disposition = static_cast<Spatial::ESpatialQueryDisposition>(R.Get(1));
	Value.UpperBound = R.Real(); Value.Score = R.Real(); Value.PathCost = R.Real(); Value.PathDistance = R.Real(); Value.PathExposure = R.Real();
	Value.PathExposureCoverage = static_cast<Spatial::ESpatialExposureCoverage>(R.Get(1)); Value.VisibleFraction = R.Real(); Value.CoincidentSampleMask = static_cast<std::uint8_t>(R.Get(1));
	return Value;
}
void Ray(QueryWire::FWriter& W, const Spatial::FSpatialQueryRayDiagnostic& Value) noexcept
{
	if (Value.SampleIndex != std::numeric_limits<std::size_t>::max() && Value.SampleIndex >= Spatial::FSpatialOverwatchDefinition::MaxSamples) { W.bValid = false; }
	QueryKey(W, Value.Key); W.Point(Value.Ray.Start); W.Point(Value.Ray.End); QueryWire::Hit(W, Value.Hit);
	W.Put(Value.SampleIndex == std::numeric_limits<std::size_t>::max() ? UINT32_MAX : Value.SampleIndex, 4);
}
Spatial::FSpatialQueryRayDiagnostic Ray(QueryWire::FReader& R) noexcept
{
	Spatial::FSpatialQueryRayDiagnostic Value;
	Value.Key = QueryKey(R); Value.Ray.Start = R.Point(); Value.Ray.End = R.Point(); Value.Hit = QueryWire::Hit(R);
	const auto Index = R.Get(4); Value.SampleIndex = Index == UINT32_MAX ? std::numeric_limits<std::size_t>::max() : static_cast<std::size_t>(Index);
	return Value;
}
void Write(QueryWire::FWriter& W, const FSpatialQueryArtifactView& Value) noexcept
{
	W.bValid = W.bValid && Value.Revision.IsValid() && Value.DefinitionKind <= ESpatialQueryDefinitionKind::Overwatch
		&& (Value.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch || Value.DefinitionId != 0) && Value.DefinitionRevision != 0 && QueryWire::ValidExposure(Value.Exposure)
		&& (Value.Exposure.PublicationId == 0 || Value.Exposure.Source == Value.Revision)
		&& Value.Rows.size() <= Spatial::FSpatialQueryLimits::MaxResults && Value.Candidates.size() <= Spatial::FSpatialQueryLimits::MaxCandidates
		&& Value.Rays.size() <= Spatial::FSpatialQueryDiagnostics::MaxRecordedRays;
	W.Put(QueryWire::ArtifactMagic, 4); W.Put(QueryWire::Version, 2); W.Put(static_cast<std::uint8_t>(Value.DefinitionKind), 1); W.Revision(Value.Revision); W.Revision(Value.TerrainRevision); QueryWire::Exposure(W, Value.Exposure);
	W.Put(Value.DefinitionId, 8); W.Put(Value.DefinitionRevision, 8); QueryWire::Stats(W, Value.Stats);
	W.Put(Value.Rows.size(), 2); W.Put(Value.Candidates.size(), 2); W.Put(Value.Rays.size(), 2); W.Put(Value.OmittedRays, 4);
	for (const auto& ValueRow : Value.Rows) { Row(W, ValueRow); }
	for (const auto& ValueCandidate : Value.Candidates) { Candidate(W, ValueCandidate); }
	for (const auto& ValueRay : Value.Rays) { Ray(W, ValueRay); }
}
}
ERuntimeStatus EncodeSpatialQueryArtifact(const FSpatialRuntimeQueryResult& Result, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Result.Value.Count > Result.Value.Rows.size()) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryArtifactView Value; Value.DefinitionKind = Result.DefinitionKind;
	Value.Revision = Result.Value.Revision; Value.TerrainRevision = Result.Value.TerrainRevision; Value.Exposure = Result.Exposure;
	Value.DefinitionId = Result.Value.DefinitionId; Value.DefinitionRevision = Result.DefinitionRevision; Value.Stats = Result.Value.Stats; Value.Rows = Result.Value.GetRows();
	if (Result.Value.Diagnostics)
	{
		Value.Candidates = Result.Value.Diagnostics->GetCandidates(); Value.Rays = Result.Value.Diagnostics->GetRays();
		if (Result.Value.Diagnostics->GetOmittedRays() > UINT32_MAX) { return ERuntimeStatus::InvalidConfiguration; }
		Value.OmittedRays = static_cast<std::uint32_t>(Result.Value.Diagnostics->GetOmittedRays());
	}
	QueryWire::FWriter Sizing{{}}; Write(Sizing, Value);
	if (!Sizing.bValid || Sizing.Offset > SpatialQueryMaxArtifactBytes) { return ERuntimeStatus::InvalidConfiguration; }
	if (Bytes.size() < Sizing.Offset) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Bytes}; Write(W, Value); OutWritten = W.Offset; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialQueryArtifact(std::span<const std::byte> Bytes, FSpatialQueryArtifactScratch& Scratch, FSpatialQueryArtifactView& Out) noexcept
{
	if (Bytes.size() < 201 || Bytes.size() > SpatialQueryMaxArtifactBytes) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FReader R{Bytes};
	if (R.Get(4) != QueryWire::ArtifactMagic || R.Get(2) != QueryWire::Version) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryArtifactView Value; Value.DefinitionKind = static_cast<ESpatialQueryDefinitionKind>(R.Get(1));
	Value.Revision = R.Revision(); Value.TerrainRevision = R.Revision(); Value.Exposure = QueryWire::Exposure(R);
	Value.DefinitionId = R.Get(8); Value.DefinitionRevision = R.Get(8); Value.Stats = QueryWire::Stats(R);
	const auto Rows = R.Get(2), Candidates = R.Get(2), Rays = R.Get(2); Value.OmittedRays = static_cast<std::uint32_t>(R.Get(4));
	if (!R.bValid || Rows > Scratch.Rows.size() || Candidates > Scratch.Candidates.size() || Rays > Scratch.Rays.size()
		|| Rows * 111 + Candidates * 96 + Rays * 138 != Bytes.size() - R.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryArtifactScratch CandidateStorage;
	for (std::size_t Index = 0; Index < Rows; ++Index) { CandidateStorage.Rows[Index] = Row(R); }
	for (std::size_t Index = 0; Index < Candidates; ++Index) { CandidateStorage.Candidates[Index] = Candidate(R); }
	for (std::size_t Index = 0; Index < Rays; ++Index) { CandidateStorage.Rays[Index] = Ray(R); }
	Value.Rows = std::span{CandidateStorage.Rows}.first(static_cast<std::size_t>(Rows)); Value.Candidates = std::span{CandidateStorage.Candidates}.first(static_cast<std::size_t>(Candidates));
	Value.Rays = std::span{CandidateStorage.Rays}.first(static_cast<std::size_t>(Rays));
	QueryWire::FWriter Sizing{{}}; Write(Sizing, Value);
	if (!R.Done() || !Sizing.bValid) { return ERuntimeStatus::InvalidConfiguration; }
	Scratch = CandidateStorage; Value.Rows = std::span{Scratch.Rows}.first(static_cast<std::size_t>(Rows));
	Value.Candidates = std::span{Scratch.Candidates}.first(static_cast<std::size_t>(Candidates)); Value.Rays = std::span{Scratch.Rays}.first(static_cast<std::size_t>(Rays));
	Out = Value; return ERuntimeStatus::Ready;
}
}
