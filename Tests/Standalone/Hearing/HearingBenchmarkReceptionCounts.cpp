#include "HearingBenchmarkReception.h"

#include <algorithm>
#include <bit>

namespace Nexus::Hearing::Tests
{
void FHearingBenchmarkReception::Accumulate(FHearingBenchmarkReceptionCounts& Totals) const noexcept
{
	Totals.QueuePushes += bIsEnqueued ? 1U : 0U;
	Totals.QueuePushed += Pushed;
	Totals.Releases += Releases;
	Totals.Ready += ReadyCount;
	Totals.Stale += Stale;
	Totals.QueueOverflows = Queue.GetOverflowGroups();
	Totals.PeakDepth = (std::max)(Totals.PeakDepth, Pushed);
	for (std::size_t Index = 0; Index < ReadyCount; ++Index)
	{
		const FHearingBenchmarkReceptionSignature Signature = GetSignature(Index);
		const FHearingReceptionResult& Result = Signature.Decision;
		Totals.Checksum =
			Totals.Checksum * 31U + Signature.Key.Sound.Frame + Signature.Key.Sound.Row + Signature.Key.Listener.Id
			+ Signature.Key.Listener.Generation + Signature.ArrivalUs + Signature.SampleUs
			+ static_cast<std::uint64_t>(Result.Status) + std::bit_cast<std::uint64_t>(Result.EffectiveFloorDb)
			+ std::bit_cast<std::uint64_t>(Result.SnrDb) + static_cast<std::uint64_t>(Result.bUsedEnvironmentFallback);
		Totals.EnvironmentFallback += Result.bUsedEnvironmentFallback ? 1U : 0U;
		Totals.Heard += Result.Status == EHearingReceptionStatus::Heard ? 1U : 0U;
		Totals.Masked += Result.Status == EHearingReceptionStatus::Masked ? 1U : 0U;
		Totals.InvalidPropagation += Result.Status == EHearingReceptionStatus::InvalidPropagation ? 1U : 0U;
		Totals.NotArrived += Result.Status == EHearingReceptionStatus::NotArrived ? 1U : 0U;
		Totals.InvalidSnapshot += Result.Status == EHearingReceptionStatus::InvalidSnapshot ? 1U : 0U;
		Totals.MissingEnvironment += Result.Status == EHearingReceptionStatus::MissingEnvironment ? 1U : 0U;
	}
}

bool FHearingBenchmarkReception::IsOrdered(const FHearingArrival& Earlier, const FHearingArrival& Later) noexcept
{
	if (Earlier.Result.ArrivalUs != Later.Result.ArrivalUs)
	{
		return Earlier.Result.ArrivalUs < Later.Result.ArrivalUs;
	}
	return Earlier.Key < Later.Key;
}

bool FHearingBenchmarkReception::VerifySchedule(
	const FHearingTimeUs DispatchAvailableUs, const std::uint64_t Produced) const noexcept
{
	using FClock = FHearingBenchmarkClock;
	if (ReadyCount != Produced || ReadyCount != Pushed || Stale != 0 || Queue.GetSize() != 0)
	{
		return false;
	}
	for (const FHearingBenchmarkRelease& Batch : Batches)
	{
		FHearingTimeUs Previous = 0;
		if (Batch.Tick != 0 && !FClock::TryGetTime(Batch.Tick - 1U, Previous))
		{
			return false;
		}
		for (std::size_t Index = Batch.Begin; Index < Batch.End; ++Index)
		{
			const FHearingTimeUs Required = (std::max)(Arrivals[Index].Result.ArrivalUs, DispatchAvailableUs);
			const EHearingReceptionStatus Status = Results[Index].Status;
			if (Snapshots[Index].SampleTimeUs != Batch.Time || Batch.Time < Required
				|| (Batch.Tick != 0 && Previous >= Required)
				|| (Index != 0 && !IsOrdered(Arrivals[Index - 1U], Arrivals[Index]))
				|| (Status != EHearingReceptionStatus::Heard && Status != EHearingReceptionStatus::Masked))
			{
				return false;
			}
		}
	}
	return true;
}
} // namespace Nexus::Hearing::Tests
