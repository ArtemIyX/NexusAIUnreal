#include "HearingBenchmarkVariant.h"

#include "HearingBenchmarkHistory.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace Nexus::Hearing::Tests
{
FHearingBenchmarkVariant::FHearingBenchmarkVariant(const std::string_view InLabel)
	: Label(InLabel)
	, bIsOptimized(InLabel != Scalar)
	, bUseCertificate(InLabel != Scalar && InLabel != Cached)
	, bUseVectorRange(InLabel == Simd)
{
}

void FHearingBenchmarkVariant::Record(
	const EHearingBenchmarkStage Stage, const std::size_t Index, const FClock::time_point Start) noexcept
{
	Times[static_cast<std::size_t>(Stage)][Index] =
		std::chrono::duration<double, std::micro>(FClock::now() - Start).count();
}

bool FHearingBenchmarkVariant::Prepare(const FHearingTerrainConfig& Config,
	const std::span<const FHearingTerrainProfile> Profiles, const std::span<const FHearingListener> Listeners,
	const std::size_t Sample)
{
	if (Sample == 0)
	{
		Host.Prepare(FHearingBenchmarkHistory::MaxSounds, FHearingBenchmarkHistory::PairCap);
		Results.resize(FHearingBenchmarkHistory::PairCap);
		Reception.Prepare(FHearingBenchmarkHistory::PairCap);
	}
	const FClock::time_point Bake = FClock::now();
	const bool bIsValidTerrain = Terrain.Prepare(Config, Profiles, bIsOptimized);
	Record(EHearingBenchmarkStage::TerrainBake, Sample, Bake);
	if (!bIsValidTerrain)
	{
		return false;
	}
	const FClock::time_point Freeze = FClock::now();
	const bool bIsValidSnapshot =
		Snapshot.Prepare({static_cast<FHearingCount>(Listeners.size()), 25.0}, Listeners, Terrain);
	Record(EHearingBenchmarkStage::SnapshotBake, Sample, Freeze);
	if (!bIsValidSnapshot)
	{
		return false;
	}
	const FClock::time_point Lookup = FClock::now();
	for (const FHearingListener& Listener : Listeners)
	{
		LookupHash += Terrain.Lookup(Listener.Position).Index;
	}
	Record(EHearingBenchmarkStage::TerrainIndex, Sample, Lookup);
	return true;
}

void FHearingBenchmarkVariant::Accumulate(
	const FHearingQueryStats& Query, const FHearingEvaluationStats& Counts) noexcept
{
	Totals.Queries.CategoryLookups += Query.CategoryLookups;
	Totals.Queries.BucketsChecked += Query.BucketsChecked;
	Totals.Queries.BucketsCulled += Query.BucketsCulled;
	Totals.Queries.ExactRangeChecks += Query.ExactRangeChecks;
	Totals.Queries.RangeBatchCalls += Query.RangeBatchCalls;
	Totals.Queries.NativeRangePositions += Query.NativeRangePositions;
	Totals.Queries.OutOfRangePairs += Query.OutOfRangePairs;
	Totals.Queries.EligiblePairs += Query.EligiblePairs;
	Totals.Queries.BudgetRejectedPairs += Query.BudgetRejectedPairs;
	Totals.Evaluations.CategoryLookups += Counts.CategoryLookups;
	Totals.Evaluations.TerrainLookups += Counts.TerrainLookups;
	Totals.Evaluations.Evaluated += Counts.Evaluated;
	Totals.Evaluations.Produced += Counts.Produced;
	Totals.Evaluations.Certified += Counts.Certified;
	Totals.Evaluations.Blocked += Counts.Blocked;
	Totals.Evaluations.Fallback += Counts.Fallback;
	Totals.Evaluations.Missing += Counts.Missing;
	Totals.Evaluations.Invalid += Counts.Invalid + Query.InvalidPairs;
}

bool FHearingBenchmarkVariant::Sample(
	const FHearing& Hearing, const std::span<const FHearingOwnedSound> Sounds, const FHearingCount Index)
{
	Reception.BeginFrame();
	const FHearingTimeUs DispatchAvailableUs = FHearingBenchmarkHistory::GetDispatchAvailableUs(Index);
	FHearingQueryStats Query;
	FHearingEvaluationStats Counts;
	const FClock::time_point Start = FClock::now();
	Outcome = Host.Build({Hearing, Snapshot, Sounds, bIsOptimized, bUseCertificate, bUseVectorRange}, Query);
	Record(EHearingBenchmarkStage::Query, Index, Start);
	ResultCount = 0;
	if (Outcome == EHearingFixtureStatus::Ok)
	{
		ResultCount = Host.GetWork().size();
		const FClock::time_point Evaluation = FClock::now();
		if (!Host.EvaluateRange(Terrain, 0, std::span<FHearingPropagationResult>(Results).first(ResultCount), Counts))
		{
			return false;
		}
		Record(EHearingBenchmarkStage::Propagation, Index, Evaluation);
		if (!MeasureReception(Index, DispatchAvailableUs))
		{
			return false;
		}
		Record(EHearingBenchmarkStage::Total, Index, Start);
		if (!Reception.VerifySchedule(DispatchAvailableUs, Counts.Produced))
		{
			return false;
		}
		Reception.Accumulate(Totals.Reception);
	}
	else if (Outcome == EHearingFixtureStatus::PairCap)
	{
		++Totals.BudgetRejectedFrames;
		OmitUnrunStages(Index);
	}
	else
	{
		return false;
	}
	Accumulate(Query, Counts);
	RecordOutcomes(Sounds.size());
	return true;
}

void FHearingBenchmarkVariant::RecordOutcomes(const std::size_t SoundCount) noexcept
{
	Totals.Sounds += SoundCount;
	for (std::size_t Index = 0; Index < ResultCount; ++Index)
	{
		const FHearingPropagationResult& Result = Results[Index];
		const FHearingWorkKey& Key = Host.GetWork()[Index].Key;
		Totals.Checksum = Totals.Checksum * 31U + Result.ArrivalUs + Key.Listener.Id
						+ std::bit_cast<std::uint64_t>(Result.ReceivedDb) + static_cast<std::uint64_t>(Result.Status);
	}
}

bool FHearingBenchmarkVariant::CompareVariant(const FHearingBenchmarkVariant& ScalarVariant) const noexcept
{
	if (Outcome != ScalarVariant.Outcome || ResultCount != ScalarVariant.ResultCount
		|| Totals.Queries.EligiblePairs != ScalarVariant.Totals.Queries.EligiblePairs
		|| Totals.Checksum != ScalarVariant.Totals.Checksum)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < ResultCount; ++Index)
	{
		FHearingPropagationResult Result = Results[Index];
		if (bUseCertificate && !ScalarVariant.bUseCertificate
			&& Result.TerrainUse == EHearingTerrainUse::CertifiedClear)
		{
			Result.TerrainUse = EHearingTerrainUse::HorizonClear;
		}
		if (Result != ScalarVariant.Results[Index]
			|| Host.GetWork()[Index].Key != ScalarVariant.Host.GetWork()[Index].Key)
		{
			return false;
		}
	}
	return CompareReceptionVariant(ScalarVariant);
}

bool FHearingBenchmarkVariant::IsAboveDiagnosticThreshold(const FHearingPropagationResult& Result) noexcept
{
	return Result.Status == EHearingStatus::Ok
		&& Result.ReceivedDb > FHearingBenchmarkHistory::DiagnosticReceivedThresholdDb;
}

bool FHearingBenchmarkVariant::CompareResolution(const FHearingBenchmarkVariant& Fine) noexcept
{
	if (Outcome != Fine.Outcome || ResultCount != Fine.ResultCount || !CompareReceptionResolution(Fine))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < ResultCount; ++Index)
	{
		if (Host.GetWork()[Index].Key != Fine.Host.GetWork()[Index].Key)
		{
			return false;
		}
		const FHearingPropagationResult& Here = Results[Index];
		const FHearingPropagationResult& Reference = Fine.Results[Index];
		Totals.ThresholdDisagreements +=
			IsAboveDiagnosticThreshold(Here) != IsAboveDiagnosticThreshold(Reference) ? 1U : 0U;
		Totals.OcclusionDisagreements += ((Here.TerrainUse == EHearingTerrainUse::HorizonBlocked)
											 != (Reference.TerrainUse == EHearingTerrainUse::HorizonBlocked))
										   ? 1U
										   : 0U;
		if (Here.Status == EHearingStatus::Ok && Reference.Status == EHearingStatus::Ok)
		{
			Totals.MaxReceivedErrorDb =
				(std::max)(Totals.MaxReceivedErrorDb, std::abs(Here.ReceivedDb - Reference.ReceivedDb));
		}
	}
	return true;
}
} // namespace Nexus::Hearing::Tests
