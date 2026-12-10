#include "Vision/Vision.h"

#include "VisionStorage.h"
#include "Vision/VisionRayPort.h"

#include <limits>
#include <new>
#include <stdexcept>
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
	try
	{
		std::unique_ptr<FVisionStorage> Prepared = std::make_unique<FVisionStorage>();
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
	catch (const std::bad_alloc&)
	{
		return EVisionStatus::AllocationFailure;
	}
	catch (const std::length_error&)
	{
		return EVisionStatus::CapacityExceeded;
	}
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
	if ((MaxSequence - NextObservation) / 2 < Storage->Profile.Limits.MaxPairs
		|| MaxSequence - NextSequence <= Storage->Profile.Limits.MaxRaysPerFrame)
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
}
