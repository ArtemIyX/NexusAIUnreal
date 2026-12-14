#include "Providers/GridTransmittanceState.h"
#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "Profiling/FoliageInsights.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::Foliage
{
bool FGridTransmittanceState::Measure(const FGridTransmittanceConfig& S, FGridTransmittanceCapacity& Out) noexcept
{
	if (S.MaxOutstandingBatches == 0 || S.MaxQueriesPerBatch == 0 || S.MaxRetainedRevisions == 0
		|| S.MaxProviderBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())
		|| S.MaxProviderBytes < sizeof(FGridTransmittanceState) + sizeof(FGridTransmittancePort)
		|| !(S.March.FogStepMetres > 0.0 && std::isfinite(S.March.FogStepMetres)))
	{
		return false;
	}
	std::size_t Available = S.MaxProviderBytes - sizeof(FGridTransmittanceState) - sizeof(FGridTransmittancePort);
	if (S.MaxOutstandingBatches > Available / sizeof(FGridTransmittanceBatch))
	{
		return false;
	}
	Available -= S.MaxOutstandingBatches * sizeof(FGridTransmittanceBatch);
	if (S.MaxQueriesPerBatch > Available / sizeof(FFoliageSequence))
	{
		return false;
	}
	Available -= S.MaxQueriesPerBatch * sizeof(FFoliageSequence);
	if (S.MaxOutstandingBatches > Available / sizeof(FTransmittanceResult) / S.MaxQueriesPerBatch)
	{
		return false;
	}
	const auto ResultsBytes = S.MaxOutstandingBatches * S.MaxQueriesPerBatch * sizeof(FTransmittanceResult);
	Out = {S.MaxProviderBytes - Available + ResultsBytes, 4};
	return true;
}
bool FGridTransmittanceState::Resize(const FGridTransmittanceConfig& S) noexcept
{
	FGridTransmittanceCapacity Capacity;
	if (!Measure(S, Capacity)) { return false; }
	if (!Batches.TryResize(S.MaxOutstandingBatches) || !SequenceScratch.TryResize(S.MaxQueriesPerBatch)
		|| !Results.TryResize(S.MaxOutstandingBatches * S.MaxQueriesPerBatch))
	{
		return false;
	}
	Config = S;
	const std::array<std::size_t, 3> Counts{Batches.capacity(), Results.capacity(), SequenceScratch.capacity()};
	constexpr std::array<std::size_t, 3> Sizes{
		sizeof(FGridTransmittanceBatch), sizeof(FTransmittanceResult), sizeof(FFoliageSequence)};
	std::size_t Available = S.MaxProviderBytes - sizeof(FGridTransmittanceState) - sizeof(FGridTransmittancePort);
	for (std::size_t Index = 0; Index < Sizes.size(); ++Index)
	{
		if (Counts[Index] > Available / Sizes[Index])
		{
			return false;
		}
		Available -= Counts[Index] * Sizes[Index];
	}
	Stats.ReservedBytes = S.MaxProviderBytes - Available;
	return true;
}

std::size_t FGridTransmittanceState::Find(const FFoliageSequence Ticket) const noexcept
{
	for (std::size_t Index = 0; Index < Batches.size(); ++Index)
	{
		if (Batches[Index].Ticket == Ticket)
		{
			return Index;
		}
	}
	return Batches.size();
}

bool FGridTransmittanceState::HasPriorLease(const std::size_t Index) const noexcept
{
	for (std::size_t Prior = 0; Prior < Index; ++Prior)
	{
		if (Batches[Prior].Snapshot.get() == Batches[Index].Snapshot.get())
		{
			return true;
		}
	}
	return false;
}

bool FGridTransmittanceState::CanRetain(const FFoliageSnapshot& New, std::size_t& Revisions) const noexcept
{
	Revisions = 1;
	std::size_t Bytes = New.GetStats().ReservedBytes;
	if (Bytes > Config.MaxRetainedSnapshotBytes)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Batches.size(); ++Index)
	{
		const FFoliageSnapshotHandle& Lease = Batches[Index].Snapshot;
		if (!Lease || Lease.get() == &New || HasPriorLease(Index))
		{
			continue;
		}
		const std::size_t LeaseBytes = Lease->GetStats().ReservedBytes;
		if (Revisions == Config.MaxRetainedRevisions || LeaseBytes > Config.MaxRetainedSnapshotBytes - Bytes)
		{
			return false;
		}
		++Revisions;
		Bytes += LeaseBytes;
	}
	return true;
}

bool FGridTransmittanceState::AreQueriesValid(const std::span<const FTransmittanceQuery> Queries) noexcept
{
	NEXUS_CHECKF(
		!Queries.empty() && Queries.size() <= SequenceScratch.size(), "Foliage query admission was not validated");
	const FFoliageSequence Revision = Queries.front().Revision;
	std::span<FFoliageSequence> Sequences(SequenceScratch.data(), Queries.size());
	for (std::size_t Index = 0; Index < Queries.size(); ++Index)
	{
		if (Queries[Index].Sequence == 0 || Queries[Index].Revision != Revision)
		{
			return false;
		}
		Sequences[Index] = Queries[Index].Sequence;
	}
	std::sort(Sequences.begin(), Sequences.end());
	return std::adjacent_find(Sequences.begin(), Sequences.end()) == Sequences.end();
}

FFoliageWork FGridTransmittanceState::ClampBudget(const FFoliageWork& Query, const FFoliageWork& Remaining) noexcept
{
	return {std::min(Query.Cells, Remaining.Cells), std::min(Query.Intersections, Remaining.Intersections),
		std::min(Query.FieldSamples, Remaining.FieldSamples)};
}

void FGridTransmittanceState::ConsumeBudget(FFoliageWork& Budget, const FFoliageWork& Completed) noexcept
{
	Budget.Cells -= Completed.Cells;
	Budget.Intersections -= Completed.Intersections;
	Budget.FieldSamples -= Completed.FieldSamples;
}

void FGridTransmittanceState::SaturatingAdd(std::uint64_t& Total, const std::uint64_t Value) noexcept
{
	constexpr std::uint64_t Limit = std::numeric_limits<std::uint64_t>::max();
	Total += std::min(Value, Limit - Total);
}

void FGridTransmittanceState::Record(const FTransmittanceResult& R) noexcept
{
	SaturatingAdd(Stats.Work.Cells, R.Work.Cells);
	SaturatingAdd(Stats.Work.Intersections, R.Work.Intersections);
	SaturatingAdd(Stats.Work.FieldSamples, R.Work.FieldSamples);
	switch (R.Status)
	{
	case ETransmittanceStatus::Exact:
		SaturatingAdd(Stats.Exact, 1);
		break;
	case ETransmittanceStatus::RegionalFallback:
		SaturatingAdd(Stats.Fallback, 1);
		break;
	case ETransmittanceStatus::InvalidInput:
		SaturatingAdd(Stats.Invalid, 1);
		break;
	case ETransmittanceStatus::Unavailable:
		SaturatingAdd(Stats.Unavailable, 1);
		break;
	case ETransmittanceStatus::Capacity:
		SaturatingAdd(Stats.BudgetExhausted, 1);
		break;
	case ETransmittanceStatus::Cancelled:
		break;
	}
}

void FGridTransmittanceState::Execute(const std::size_t Slot, const std::span<const FTransmittanceQuery> Queries) noexcept
{
	NEXUS_FOLIAGE_SCOPE(NexusFoliage_GridTraversal);
	FFoliageWork Remaining = Config.BatchBudget;
	const std::size_t Offset = Slot * Config.MaxQueriesPerBatch;
	if (Config.bHasBatchReuse)
	{
		ReuseIndices.fill(Queries.size());
	}
	for (std::size_t Index = 0; Index < Queries.size(); ++Index)
	{
		const FTransmittanceQuery& Query = Queries[Index];
		FFoliageMarchConfig ConfigForQuery = Config.March;
		ConfigForQuery.Budget = ClampBudget(Config.March.Budget, Remaining);
		FTransmittanceResult& Result = Results[Offset + Index];
		if (!Config.bHasBatchReuse)
		{
			Result = FFoliageGridMarcher::March(*Batches[Slot].Snapshot, Query, ConfigForQuery);
		}
		else
		{
			std::size_t& Prior = ReuseIndices[GetReuseSlot(Query)];
			if (Prior < Index && MatchesQuery(Query, Queries[Prior])
				&& FitsBudget(Results[Offset + Prior].Work, ConfigForQuery.Budget))
			{
				Result = Results[Offset + Prior];
				Result.Sequence = Query.Sequence;
				SaturatingAdd(Stats.ReusedQueries, 1);
			}
			else
			{
				Result = FFoliageGridMarcher::March(*Batches[Slot].Snapshot, Query, ConfigForQuery);
				if (Result.Status == ETransmittanceStatus::Exact || Result.Status == ETransmittanceStatus::RegionalFallback)
				{
					Prior = Index;
				}
			}
		}
		ConsumeBudget(Remaining, Result.Work);
		Record(Result);
	}
}

std::size_t FGridTransmittanceState::GetReuseSlot(const FTransmittanceQuery& Q) noexcept
{
	const std::uint64_t Bits = std::bit_cast<std::uint64_t>(Q.From.X) ^ std::rotl(std::bit_cast<std::uint64_t>(Q.From.Y), 11)
		^ std::rotl(std::bit_cast<std::uint64_t>(Q.From.Z), 23) ^ std::rotl(std::bit_cast<std::uint64_t>(Q.To.X), 31)
		^ std::rotl(std::bit_cast<std::uint64_t>(Q.To.Y), 41) ^ std::rotl(std::bit_cast<std::uint64_t>(Q.To.Z), 53)
		^ (static_cast<std::uint64_t>(Q.Tier) << 2) ^ static_cast<std::uint64_t>(Q.Purpose);
	constexpr std::uint64_t Multiplier = 0x9E3779B97F4A7C15ULL;
	return static_cast<std::size_t>(((Bits ^ (Bits >> 32)) * Multiplier) >> (64 - std::countr_zero(ReuseSlots)));
}

bool FGridTransmittanceState::MatchesQuery(const FTransmittanceQuery& A, const FTransmittanceQuery& B) noexcept
{
	return A.Revision == B.Revision && A.SampleUs == B.SampleUs && A.Tier == B.Tier && A.Purpose == B.Purpose
		&& std::bit_cast<std::uint64_t>(A.From.X) == std::bit_cast<std::uint64_t>(B.From.X)
		&& std::bit_cast<std::uint64_t>(A.From.Y) == std::bit_cast<std::uint64_t>(B.From.Y)
		&& std::bit_cast<std::uint64_t>(A.From.Z) == std::bit_cast<std::uint64_t>(B.From.Z)
		&& std::bit_cast<std::uint64_t>(A.To.X) == std::bit_cast<std::uint64_t>(B.To.X)
		&& std::bit_cast<std::uint64_t>(A.To.Y) == std::bit_cast<std::uint64_t>(B.To.Y)
		&& std::bit_cast<std::uint64_t>(A.To.Z) == std::bit_cast<std::uint64_t>(B.To.Z);
}

bool FGridTransmittanceState::FitsBudget(const FFoliageWork& Work, const FFoliageWork& Budget) noexcept
{
	return Work.Cells <= Budget.Cells && Work.Intersections <= Budget.Intersections
		&& Work.FieldSamples <= Budget.FieldSamples;
}
}
