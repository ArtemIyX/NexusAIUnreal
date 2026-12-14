#include "HearingBenchmarkVariant.h"

namespace Nexus::Hearing::Tests
{
void FHearingBenchmarkVariant::OmitUnrunStages(const std::size_t Index) noexcept
{
	for (std::size_t Stage = static_cast<std::size_t>(EHearingBenchmarkStage::Propagation); Stage < Stages; ++Stage)
	{
		Times[Stage][Index] = Unmeasured;
	}
}

bool FHearingBenchmarkVariant::MeasureReception(
	const FHearingCount Index, const FHearingTimeUs DispatchAvailableUs) noexcept
{
	const FClock::time_point Push = FClock::now();
	const bool bIsQueued =
		Reception.Enqueue(Host.GetWork(), std::span<const FHearingPropagationResult>(Results).first(ResultCount));
	Record(EHearingBenchmarkStage::QueuePush, Index, Push);
	if (!bIsQueued)
	{
		return false;
	}

	const FClock::time_point Release = FClock::now();
	const bool bIsDrained = Reception.Drain(DispatchAvailableUs, Snapshot);
	Record(EHearingBenchmarkStage::QueueRelease, Index, Release);
	if (!bIsDrained)
	{
		return false;
	}
	const FClock::time_point Selection = FClock::now();
	Reception.SelectSnapshots();
	Record(EHearingBenchmarkStage::SnapshotSelection, Index, Selection);

	const FClock::time_point Evaluation = FClock::now();
	Reception.Evaluate();
	Record(EHearingBenchmarkStage::Reception, Index, Evaluation);
	return true;
}

bool FHearingBenchmarkVariant::HasReceptionCoverage() const noexcept
{
	const FHearingBenchmarkReceptionCounts& Stats = Totals.Reception;
	return Stats.Heard != 0 && Stats.Masked != 0 && Stats.EnvironmentFallback != 0;
}

bool FHearingBenchmarkVariant::CompareReceptionVariant(const FHearingBenchmarkVariant& Other) const noexcept
{
	if (Reception.GetReadyCount() != Other.Reception.GetReadyCount())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Reception.GetReadyCount(); ++Index)
	{
		if (Reception.GetSignature(Index) != Other.Reception.GetSignature(Index))
		{
			return false;
		}
	}
	return true;
}

bool FHearingBenchmarkVariant::CompareReceptionResolution(const FHearingBenchmarkVariant& Fine) noexcept
{
	if (Reception.GetReadyCount() != Fine.Reception.GetReadyCount())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Reception.GetReadyCount(); ++Index)
	{
		const FHearingBenchmarkReceptionSignature Row = Reception.GetSignature(Index);
		const FHearingBenchmarkReceptionSignature Reference = Fine.Reception.GetSignature(Index);
		if (Row.Key != Reference.Key || Row.ArrivalUs != Reference.ArrivalUs || Row.SampleUs != Reference.SampleUs)
		{
			return false;
		}
		const bool bIsHeard = Row.Decision.Status == EHearingReceptionStatus::Heard;
		const bool bIsReferenceHeard = Reference.Decision.Status == EHearingReceptionStatus::Heard;
		++Totals.Reception.HeardComparisons;
		Totals.Reception.HeardDisagreements += bIsHeard != bIsReferenceHeard ? 1U : 0U;
	}
	return true;
}
} // namespace Nexus::Hearing::Tests
