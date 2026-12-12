#include "Spatial/SpatialQueryDiagnostics.h"
#include "SpatialQueryJobData.h"

namespace Nexus::Spatial
{
std::size_t FSpatialQueryJobData::RecordCandidate(const FSpatialQueryKey& Key, const FSpatialNavLocation& Location) noexcept
{
	if (!Diagnostics || Diagnostics->CandidateCount == Diagnostics->Candidates.size())
	{
		return static_cast<std::size_t>(-1);
	}
	const std::size_t Index = Diagnostics->CandidateCount++;
	Diagnostics->Candidates[Index] = {Key, Location};
	return Index;
}

void FSpatialQueryJobData::RecordDisposition(std::size_t Index, ESpatialQueryDisposition Disposition) noexcept
{
	if (Diagnostics && Index < Diagnostics->CandidateCount)
	{
		Diagnostics->Candidates[Index].Disposition = Disposition;
	}
}

void FSpatialQueryJobData::RecordNavigation(const FSpatialQueryCandidate& Candidate) noexcept
{
	if (Diagnostics && Candidate.Diagnostic < Diagnostics->CandidateCount)
	{
		FSpatialQueryCandidateDiagnostic& Diagnostic = Diagnostics->Candidates[Candidate.Diagnostic];
		Diagnostic.Location = Candidate.Row.Location;
		Diagnostic.UpperBound = Candidate.Upper;
		Diagnostic.PathCost = Candidate.Row.PathCost;
		Diagnostic.PathDistance = Candidate.Row.PathDistance;
		Diagnostic.PathExposure = Candidate.Row.PathExposure;
		Diagnostic.PathExposureCoverage = Candidate.Row.PathExposureCoverage;
	}
}

void FSpatialQueryJobData::RecordBlock(const FSpatialQueryRayBlock& Block, std::span<const FSpatialRayHit> Results,
	ESpatialQueryDisposition Disposition, const FSpatialQueryRow& Row) noexcept
{
	if (!Diagnostics)
	{
		return;
	}
	const FSpatialQueryCandidate& Candidate = Candidates[Block.Candidate];
	RecordDisposition(Candidate.Diagnostic, Disposition);
	if (Candidate.Diagnostic < Diagnostics->CandidateCount)
	{
		FSpatialQueryCandidateDiagnostic& Diagnostic = Diagnostics->Candidates[Candidate.Diagnostic];
		Diagnostic.Score = Row.Score;
		Diagnostic.VisibleFraction = Row.VisibleFraction;
		Diagnostic.CoincidentSampleMask = Block.CoincidentSampleMask;
	}
	std::size_t SampleIndex = 0;
	for (std::size_t Index = 0; Index < Results.size(); ++Index)
	{
		if (Diagnostics->RayCount == Diagnostics->Rays.size())
		{
			break;
		}
		FSpatialQueryRayDiagnostic& Diagnostic = Diagnostics->Rays[Diagnostics->RayCount++];
		Diagnostic = {Candidate.Row.Key, Block.Rays[Index], Results[Index]};
		if (Request.Overwatch)
		{
			while ((Block.CoincidentSampleMask & (1U << SampleIndex)) != 0)
			{
				++SampleIndex;
			}
			Diagnostic.SampleIndex = SampleIndex;
			++SampleIndex;
		}
	}
}

void FSpatialQueryJobData::RecordPruned() noexcept
{
	if (!Diagnostics)
	{
		return;
	}
	for (std::size_t Index = ScoredBlocks; Index < PacketCount; ++Index)
	{
		RecordDisposition(Candidates[Blocks[Index].Candidate].Diagnostic, ESpatialQueryDisposition::BoundPruned);
	}
	for (std::size_t Index = Cursor; Index < CandidateCount; ++Index)
	{
		RecordDisposition(Candidates[Index].Diagnostic, ESpatialQueryDisposition::BoundPruned);
	}
}

void FSpatialQueryJobData::PublishDiagnostics() noexcept
{
	if (!Diagnostics)
	{
		return;
	}
	for (FSpatialQueryCandidateDiagnostic& Diagnostic : std::span{Diagnostics->Candidates}.first(Diagnostics->CandidateCount))
	{
		for (const FSpatialQueryRow& Row : Result.GetRows())
		{
			if (Diagnostic.Key == Row.Key)
			{
				Diagnostic.Disposition = ESpatialQueryDisposition::Selected;
				break;
			}
		}
	}
	Diagnostics->OmittedRays = Stats.RaysSubmitted - Diagnostics->RayCount;
	Result.Diagnostics = std::move(Diagnostics);
}
}
