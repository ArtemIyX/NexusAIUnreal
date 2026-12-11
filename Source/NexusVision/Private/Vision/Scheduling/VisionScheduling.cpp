#include "VisionStorage.h"

#include "VisionMath.h"
#include "Vision/VisionRayPort.h"

#include <algorithm>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <limits>

#include "VisionTrace.h"

namespace Nexus::Vision
{
FVisionTimeUs FVisionStorage::GetRefresh(const FVisPair& Pair) const noexcept
{
	if (Pair.Candidate.bIsEngaged)
	{
		return Profile.EngagedRefreshUs;
	}
	if (Pair.Candidate.Tier == EVisionTier::Far)
	{
		return Profile.FarRefreshUs;
	}
	if (Pair.Stage >= EVisionStage::Identified)
	{
		return Profile.IdentifiedRefreshUs;
	}
	return Pair.Stage > EVisionStage::None ? Profile.NoticedRefreshUs : Profile.UnseenRefreshUs;
}

FVisionTimeUs FVisionStorage::GetInitialRefreshDelay(const FVisPair& Pair) const noexcept
{
	if (Profile.MaxInitialRefreshDelayUs == 0 || Pair.Candidate.bIsEngaged)
	{
		return 0;
	}
	const FPairKey& Key = Pair.Candidate.Key;
	constexpr std::uint64_t Multiplier = 0x9E3779B97F4A7C15ULL;
	std::uint64_t Hash = Key.Observer.Id * Multiplier;
	Hash ^= Key.Target.Id + Multiplier + (Hash << 6) + (Hash >> 2);
	Hash ^= Key.Audience + Multiplier + (Hash << 6) + (Hash >> 2);
	Hash ^= static_cast<std::uint64_t>(Key.Observer.Generation) << 32 | Key.Target.Generation;
	Hash = (Hash ^ (Hash >> 32)) * Multiplier;
	const FVisionTimeUs Limit = std::min(Profile.MaxInitialRefreshDelayUs, Pair.DeadlinePeriodUs - 1);
	return (Hash ^ (Hash >> 32)) % (Limit + 1);
}

FRayDue FVisionStorage::BuildDue(const std::size_t Slot) const noexcept
{
	const FVisPair& Pair = Pairs[Slot];
	FRayDue Work;
	Work.Slot = Slot;
	Work.Ordinal = Due.size();
	Work.Deadline = Pair.NextDueUs;
	Work.bIsEngaged = Pair.Candidate.bIsEngaged;
	Work.Priority = static_cast<double>(static_cast<std::size_t>(Pair.Stage) + 1U) * Pair.Candidate.Threat
				  * Pair.Candidate.AngularSize * Profile.ZoneGain[Pair.Candidate.Zone];
	const FVisionPointMask Pending = Pair.PendingPoints & Pair.Candidate.Available;
	const FVisionPointMask Mask = Pending != 0 ? Pending : Pair.Candidate.Available;
	const bool bIsFar = !Pair.Candidate.bIsEngaged && Pair.Candidate.Tier == EVisionTier::Far;
	const std::size_t Max = bIsFar ? 1 : FRayDue::MaxRefreshPoints;
	const bool bIsInitial = !Pair.bHasCompletedRefresh;
	const bool bIsUnseen = !Pair.Candidate.bIsEngaged && Pair.Stage == EVisionStage::None;
	const bool bIsChestAndRotating = Pending == 0 && !bIsInitial && !Pair.Candidate.bIsEngaged && !bIsFar
								  && Pair.Stage > EVisionStage::None && Pair.Stage < EVisionStage::Identified;
	const std::size_t Start = Pending == 0 && (bIsFar || bIsInitial || bIsUnseen) ? 0 : Pair.Cursor;
	FVisionPointMask Remaining = Mask;
	if (bIsChestAndRotating)
	{
		Work.Points[Work.Count++] = 0;
		Remaining &= static_cast<FVisionPointMask>(~FVisionMath::PointBit(0));
	}
	for (std::size_t Offset = 0; Offset < Profile.Limits.MaxBodyPoints && Work.Count < Max; ++Offset)
	{
		const std::size_t Point = (Start + Offset) % Profile.Limits.MaxBodyPoints;
		if ((Remaining & FVisionMath::PointBit(Point)) != 0)
		{
			Work.Points[Work.Count++] = Point;
		}
	}
	return Work;
}

void FVisionStorage::Plan(const FVisionTimeUs NowUs, FVisionTiming* const Timing) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_PlanRays);
	const FVisionTimer Timer(FVisionTimer::Field(Timing, &FVisionTiming::SchedulingNs));
	Due.clear();
	for (const std::size_t Slot : Active)
	{
		const FVisPair& Pair = Pairs[Slot];
		if (Pair.NextDueUs <= NowUs)
		{
			Due.push_back(BuildDue(Slot));
			const FVisionTimeUs Age = NowUs - Pair.NextDueUs;
			Counters.OldestDueAgeUs = std::max(Counters.OldestDueAgeUs, Age);
		}
	}
}

bool FVisionStorage::ReserveLess(const FRayDue& Lhs, const FRayDue& Rhs) noexcept
{
	if (Lhs.bIsEngaged != Rhs.bIsEngaged)
	{
		return Lhs.bIsEngaged;
	}
	if (Lhs.Deadline != Rhs.Deadline)
	{
		return Lhs.Deadline < Rhs.Deadline;
	}
	return Lhs.Ordinal < Rhs.Ordinal;
}

bool FVisionStorage::PriorityLess(const FRayDue& Lhs, const FRayDue& Rhs) noexcept
{
	if (Lhs.Priority != Rhs.Priority)
	{
		return Lhs.Priority > Rhs.Priority;
	}
	if (Lhs.Deadline != Rhs.Deadline)
	{
		return Lhs.Deadline < Rhs.Deadline;
	}
	return Lhs.Ordinal < Rhs.Ordinal;
}

void FVisionStorage::FillRequests(const FVisionFrame& Frame, const FVisionSequence Ticket,
	const std::span<FVisionRayRequest> Buffer, const bool bIsReserve, std::size_t& Count) noexcept
{
	const std::size_t Limit = bIsReserve ? Profile.Limits.EngagedReserve : Buffer.size();
	for (FRayDue& Work : Due)
	{
		if (Count == Limit || (bIsReserve && !Work.bIsEngaged))
		{
			break;
		}
		const FVisPair& Pair = Pairs[Work.Slot];
		const FCandidate& Candidate = Pair.Candidate;
		for (; Work.Scheduled < Work.Count && Count < Limit; ++Work.Scheduled)
		{
			const std::size_t Point = Work.Points[Work.Scheduled];
			Buffer[Count] = {Candidate.Key.Observer, Candidate.Key.Target, Frame.Observers[Candidate.ObserverIndex].Eye,
				Frame.Targets[Candidate.TargetIndex].Points[Point], static_cast<EVisionPoint>(Point),
				Profile.OcclusionMask, Profile.EndpointToleranceMetres, Frame.NowUs, Frame.Id, Ticket + Count + 1,
				Pair.Generation, Work.Slot, Candidate.bIsEngaged ? EVisionTier::Near : Candidate.Tier};
			++Count;
		}
	}
}

void FVisionStorage::BookkeepRays(const FVisionTimeUs NowUs, const std::span<const FVisionRayRequest> Accepted) noexcept
{
	for (const FVisionRayRequest& Request : Accepted)
	{
		FVisPair& Pair = Pairs[Request.PairSlot];
		const std::size_t Point = static_cast<std::size_t>(Request.Point);
		Pair.Points[Point].LatestAccepted = Request.Sequence;
		Pair.Cursor = (Point + 1) % Profile.Limits.MaxBodyPoints;
	}
	for (const FRayDue& Work : Due)
	{
		FVisPair& Pair = Pairs[Work.Slot];
		const std::size_t Scheduled = Accepted.empty() ? 0 : Work.Scheduled;
		if (Scheduled != 0)
		{
			Pair.PendingPoints = 0;
			for (std::size_t Index = Scheduled; Index < Work.Count; ++Index)
			{
				Pair.PendingPoints |= FVisionMath::PointBit(Work.Points[Index]);
			}
		}
		Counters.RaysDeferred += Work.Count - Scheduled;
		AccountDeadline(Pair, NowUs, Scheduled == Work.Count);
	}
}

void FVisionStorage::AccountDeadline(FVisPair& Pair, const FVisionTimeUs NowUs, const bool bIsCompleted) noexcept
{
	const FVisionTimeUs Period = Pair.DeadlinePeriodUs;
	const FVisionTimeUs Opportunities = (NowUs - Pair.NextDueUs) / Period + 1;
	const FVisionTimeUs Misses = Opportunities - (bIsCompleted ? 1U : 0U);
	if (Misses > Pair.MissedPeriods)
	{
		constexpr FVisionTimeUs MaxCount = (std::numeric_limits<std::size_t>::max)();
		const std::size_t New = static_cast<std::size_t>(std::min(MaxCount, Misses - Pair.MissedPeriods));
		Counters.MissedDeadlines = FVisionMath::SaturatingAdd(Counters.MissedDeadlines, New);
		if (Pair.Candidate.bIsEngaged)
		{
			Counters.MissedEngagedDeadlines = FVisionMath::SaturatingAdd(Counters.MissedEngagedDeadlines, New);
		}
		Pair.MissedPeriods = Misses;
	}
	if (bIsCompleted)
	{
		// Preserve the current phase until the pair changes rate.
		const FVisionTimeUs NewPeriod = GetRefresh(Pair);
		Pair.NextDueUs = NewPeriod == Period ? Pair.NextDueUs + Opportunities * Period : NowUs + NewPeriod;
		Pair.DeadlinePeriodUs = NewPeriod;
		Pair.LastRefreshUs = NowUs;
		Pair.bHasCompletedRefresh = true;
		Pair.MissedPeriods = 0;
	}
}

EVisionStatus FVisionStorage::Submit(
	const FVisionFrame& Frame, IVisionRayPort& Port, FVisionSequence& NextSequence) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_SubmitRays);
	const FVisionTimer Timer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::SubmissionNs));
	if (Due.empty())
	{
		return EVisionStatus::Ok;
	}
	if (FreeBatches.empty())
	{
		BookkeepRays(Frame.NowUs, {});
		return EVisionStatus::Backpressure;
	}
	const std::size_t Slot = FreeBatches.back();
	const std::size_t BatchSize = Profile.Limits.MaxRaysPerFrame;
	const std::span<FVisionRayRequest> Buffer(Requests.data() + Slot * BatchSize, BatchSize);
	const FVisionSequence Ticket = NextSequence;
	std::size_t Count = 0;
	{
		NEXUS_VISION_SCOPE(NexusVision_RankRays);
		const FVisionTimer RankTimer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::SchedulingNs));
		if (Profile.Limits.EngagedReserve != 0)
		{
			std::sort(Due.begin(), Due.end(), ReserveLess);
			FillRequests(Frame, Ticket, Buffer, true, Count);
		}
		if (Count < BatchSize)
		{
			std::sort(Due.begin(), Due.end(), PriorityLess);
			FillRequests(Frame, Ticket, Buffer, false, Count);
		}
	}
	const std::span<const FVisionRayRequest> Proposed = Buffer.first(Count);
	NEXUS_CHECKF(!Proposed.empty(), "A submitted Vision batch must contain at least one request.");
	EVisionSubmitStatus Result = EVisionSubmitStatus::Unavailable;
	{
		NEXUS_VISION_SCOPE(NexusVision_AdapterSubmit);
		const FVisionTimer AdapterTimer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::AdapterNs));
		Result = Port.Submit(Ticket, Proposed);
	}
	if (Result != EVisionSubmitStatus::Accepted)
	{
		BookkeepRays(Frame.NowUs, {});
		return Result == EVisionSubmitStatus::Backpressure ? EVisionStatus::Backpressure
														   : EVisionStatus::AdapterUnavailable;
	}
	BookkeepRays(Frame.NowUs, Proposed);
	NextSequence += Count + 1;
	FreeBatches.pop_back();
	BatchOrder.push_back(Slot);
	Batches[Slot] = {Ticket, Frame.NowUs + Profile.BatchTimeoutUs, Count, false};
	BoundPort = &Port;
	InFlightHighWater = std::max(InFlightHighWater, BatchOrder.size());
	Counters.InFlight = BatchOrder.size();
	Counters.InFlightHighWater = InFlightHighWater;
	Counters.RaysScheduled = Count;
	return EVisionStatus::Ok;
}
}
