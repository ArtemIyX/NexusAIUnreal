#include "Vision/Vision.h"

#include "VisionStorage.h"
#include "Vision/VisionRayPort.h"

#include <limits>
#include <utility>

namespace Nexus::Vision
{
FVision::FVision() noexcept = default;
FVision::~FVision() = default;

EVisionStatus FVision::Prepare(const FVisionProfile& Profile) noexcept
{
	if (Storage && Storage->BoundPort != nullptr)
	{
		return EVisionStatus::Pending;
	}
	FVisionPreparation Preparation;
	const auto Validation = MeasurePreparation(Profile, Preparation);
	if (Validation != EVisionStatus::Ok)
	{
		return Validation;
	}
	RuntimeSupport::TUnique<FVisionStorage> Prepared = RuntimeSupport::TryMakeUnique<FVisionStorage>();
	if (!Prepared)
	{
		return EVisionStatus::AllocationFailure;
	}
	const EVisionStatus Status = Prepared->Prepare(Profile);
	if (Status != EVisionStatus::Ok)
	{
		return Status;
	}
	if (Storage)
	{
		Prepared->LastFrame = Storage->LastFrame;
		Prepared->LastTime = Storage->LastTime;
	}
	Storage = std::move(Prepared);
	return EVisionStatus::Ok;
}

EVisionStatus FVision::MeasurePreparation(const FVisionProfile& Profile, FVisionPreparation& Out) noexcept
{
	return FVisionStorage::MeasurePreparation(Profile, Out);
}
FVisionIdentitySeeds FVision::ReadIdentitySeeds() const noexcept
{
	return {NextSequence, NextObservation};
}
EVisionStatus FVision::SetInitialIdentitySeeds(FVisionIdentitySeeds Seeds) noexcept
{
	if (!Storage)
	{
		return EVisionStatus::NotPrepared;
	}
	if (Storage->LastFrame != 0 || !Storage->IsDrained() || Storage->ActiveCount() != 0 || !Seeds.NextSequence || !Seeds.NextObservation ||
		Seeds.NextSequence == UINT64_MAX || Seeds.NextObservation == UINT64_MAX || Seeds.NextSequence < NextSequence ||
		Seeds.NextObservation < NextObservation)
	{
		return EVisionStatus::InvalidInput;
	}
	NextSequence = Seeds.NextSequence;
	NextObservation = Seeds.NextObservation;
	return EVisionStatus::Ok;
}
EVisionStatus FVision::ValidateFrame(const FVisionFrame& Frame, const IVisionRayPort& Port) const noexcept
{
	return Storage ? Storage->ValidateFrame(Frame, Port) : EVisionStatus::NotPrepared;
}
EVisionStatus FVision::AdvanceWithoutFrame(FVisionFrameId Id, FVisionTimeUs NowUs, IVisionRayPort& Port) noexcept
{
	if (!Storage)
	{
		return EVisionStatus::NotPrepared;
	}
	const FVisionFrame Clock{Id, NowUs};
	const auto Validation = Storage->ValidateFrame(Clock, Port);
	if (Validation != EVisionStatus::Ok)
	{
		return Validation;
	}
	if ((UINT64_MAX - NextObservation) / 2 < Storage->Profile.Limits.MaxPairs)
	{
		return EVisionStatus::SequenceExhausted;
	}
	Storage->Counters = {};
	Storage->Counters.ActivePairs = Storage->ActiveCount();
	Storage->Transitions.clear();
	Storage->Advance(Clock, NextObservation);
	Storage->Poll(NowUs, Port, nullptr);
	Storage->Publish(Clock, NextObservation);
	Storage->LastFrame = Id;
	Storage->LastTime = NowUs;
	Storage->RecordInsights();
	return EVisionStatus::Ok;
}
EVisionStatus FVision::ResetAfterDrain() noexcept
{
	if (!Storage)
	{
		return EVisionStatus::NotPrepared;
	}
	if (!Storage->IsDrained())
	{
		return EVisionStatus::Pending;
	}
	Storage->ResetAfterDrain();
	return EVisionStatus::Ok;
}
EVisionStatus FVision::Update(const FVisionFrame& Frame, IVisionRayPort& Port) noexcept
{
	if (!Storage)
	{
		return EVisionStatus::NotPrepared;
	}
	const EVisionStatus Validation = Storage->ValidateFrame(Frame, Port);
	if (Validation != EVisionStatus::Ok)
	{
		return Validation;
	}
	constexpr FVisionSequence MaxSequence = (std::numeric_limits<FVisionSequence>::max)();
	if ((MaxSequence - NextObservation) / 2 < Storage->Profile.Limits.MaxPairs ||
		MaxSequence - NextSequence <= Storage->Profile.Limits.MaxRaysPerFrame)
	{
		return EVisionStatus::SequenceExhausted;
	}

	if (Frame.Timing != nullptr)
	{
		*Frame.Timing = {};
	}
	Storage->Counters = {};
	Storage->Transitions.clear();
	Storage->Advance(Frame, NextObservation);
	Storage->Gather(Frame);
	Storage->Select(Frame);
	Storage->Poll(Frame.NowUs, Port, Frame.Timing);
	Storage->Publish(Frame, NextObservation);
	Storage->Plan(Frame.NowUs, Frame.Timing);
	const std::uint64_t PollAdapterNs = Frame.Timing != nullptr ? Frame.Timing->AdapterNs : 0;
	const std::uint64_t PlanNs = Frame.Timing != nullptr ? Frame.Timing->SchedulingNs : 0;
	const EVisionStatus Status = Storage->Submit(Frame, Port, NextSequence);
	if (Frame.Timing != nullptr)
	{
		Frame.Timing->ResultsNs -= PollAdapterNs;
		Frame.Timing->SubmissionNs -= (Frame.Timing->AdapterNs - PollAdapterNs) + (Frame.Timing->SchedulingNs - PlanNs);
	}
	Storage->LastFrame = Frame.Id;
	Storage->LastTime = Frame.NowUs;
	Storage->RecordInsights();
	return Status;
}

EVisionStatus FVision::Shutdown(IVisionRayPort& Port) noexcept
{
	if (!Storage)
	{
		return EVisionStatus::NotPrepared;
	}
	if (Storage->BoundPort != nullptr && Storage->BoundPort != &Port)
	{
		return EVisionStatus::InvalidInput;
	}
	Storage->bIsShuttingDown = true;
	Storage->Observations.clear();
	Storage->Transitions.clear();
	Storage->Poll(Storage->LastTime, Port, nullptr);
	return Storage->BoundPort == nullptr ? EVisionStatus::Ok : EVisionStatus::Pending;
}

std::span<const FVisionObservation> FVision::GetObservations() const noexcept
{
	return Storage ? std::span<const FVisionObservation>{Storage->Observations} : std::span<const FVisionObservation>{};
}

std::span<const FVisionTransition> FVision::GetTransitions() const noexcept
{
	return Storage ? std::span<const FVisionTransition>{Storage->Transitions} : std::span<const FVisionTransition>{};
}

FVisionCounters FVision::GetCounters() const noexcept
{
	return Storage ? Storage->Counters : FVisionCounters{};
}

std::size_t FVision::GetReservedBytes() const noexcept
{
	return Storage ? Storage->ReservedBytes : 0;
}
} // namespace Nexus::Vision
