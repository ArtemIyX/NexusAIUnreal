#include "Vision/Integration/VisionTransmittancePort.h"
#include "Integration/VisionTransmittanceState.h"
#include "VisionTrace.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <utility>

namespace Nexus::Vision
{
FVisionTransmittancePort::FVisionTransmittancePort() noexcept = default;
FVisionTransmittancePort::~FVisionTransmittancePort()
{
	NEXUS_CHECKF(!State || State->Stats.Outstanding == 0, "Vision composition must retire outstanding child tickets before destruction.");
}

EVisionStatus FVisionTransmittancePort::MeasurePreparation(const FVisionTransmittanceLimits& Limits, FVisionPortPreparation& Out) noexcept
{
	return FVisionTransmittanceState::MeasurePreparation(Limits, Out);
}
EVisionStatus FVisionTransmittancePort::Prepare(const FVisionTransmittanceLimits& Limits) noexcept
{
	if (State && State->Stats.Outstanding != 0)
	{
		return EVisionStatus::Pending;
	}
	if (Limits.MaxOutstandingBatches == 0 || Limits.MaxRaysPerBatch == 0)
	{
		return EVisionStatus::InvalidInput;
	}
	FVisionPortPreparation Preparation;
	const auto Validation = MeasurePreparation(Limits, Preparation);
	if (Validation != EVisionStatus::Ok)
	{
		return Validation;
	}
	RuntimeSupport::TUnique<FVisionTransmittanceState> Next = RuntimeSupport::TryMakeUnique<FVisionTransmittanceState>();
	if (!Next)
	{
		return EVisionStatus::AllocationFailure;
	}
	const EVisionStatus Status = Next->Resize(Limits);
	if (Status != EVisionStatus::Ok)
	{
		return Status;
	}
	State = std::move(Next);
	return EVisionStatus::Ok;
}

EVisionStatus FVisionTransmittancePort::BindProviders(IVisionRayPort& Solid, Foliage::ITransmittancePort& Media) noexcept
{
	if (!State)
	{
		return EVisionStatus::NotPrepared;
	}
	if (State->Stats.Outstanding != 0)
	{
		return EVisionStatus::Pending;
	}
	if (&Solid == this)
	{
		return EVisionStatus::InvalidInput;
	}
	State->Solid = &Solid;
	State->Media = &Media;
	State->Admission = {};
	return EVisionStatus::Ok;
}

void FVisionTransmittancePort::SetAdmission(const FVisionTransmittanceAdmission& Admission) noexcept
{
	if (State)
	{
		State->Admission = Admission;
	}
}

FVisionTransmittanceStats FVisionTransmittancePort::GetStats() const noexcept
{
	return State ? State->Stats : FVisionTransmittanceStats{};
}

EVisionSubmitStatus FVisionTransmittancePort::Submit(const FVisionSequence Ticket,
													 const std::span<const FVisionRayRequest> Requests) noexcept
{
	if (!State || !State->Solid || !State->Media || Ticket == 0 || Requests.empty() || State->Find(Ticket) != State->Batches.size())
	{
		return EVisionSubmitStatus::Unavailable;
	}
	const std::size_t Slot = State->Find(0);
	if (Slot == State->Batches.size() || Requests.size() > State->Limits.MaxRaysPerBatch)
	{
		return EVisionSubmitStatus::Backpressure;
	}
	if (!State->CopySequences(Slot, Requests))
	{
		return EVisionSubmitStatus::Unavailable;
	}
	EVisionSubmitStatus Accepted;
	{
		NEXUS_VISION_SCOPE(NexusFoliage_SolidSubmit);
		Accepted = State->Solid->Submit(Ticket, Requests);
	}
	if (Accepted != EVisionSubmitStatus::Accepted)
	{
		return Accepted;
	}
	FVisionTransmittanceBatch& Batch = State->Batches[Slot];
	Batch = {};
	Batch.Ticket = Ticket;
	Batch.Revision = State->Admission.SceneRevision;
	Batch.Count = Requests.size();
	Batch.bIsSolidPending = true;
	++State->Stats.Outstanding;
	State->SubmitMedia(Slot, Requests);
	return EVisionSubmitStatus::Accepted;
}

FVisionPoll FVisionTransmittancePort::Poll(const FVisionSequence Ticket, const std::span<FVisionRayResult> Results) noexcept
{
	if (!State || Ticket == 0)
	{
		return {};
	}
	const std::size_t Slot = State->Find(Ticket);
	if (Slot == State->Batches.size())
	{
		return {};
	}
	State->PollChildren(Slot);
	FVisionTransmittanceBatch& Batch = State->Batches[Slot];
	if (Batch.bIsSolidPending || Batch.bIsMediaPending || (!Batch.bIsCancelling && Results.size() < Batch.Count))
	{
		return {};
	}
	FVisionPoll Completed{EVisionPollStatus::Cancelled};
	if (!Batch.bIsCancelling)
	{
		State->Join(Slot, Results.first(Batch.Count));
		Completed = {EVisionPollStatus::Complete, Batch.Count};
	}
	Batch = {};
	--State->Stats.Outstanding;
	return Completed;
}

void FVisionTransmittancePort::RequestCancel(const FVisionSequence Ticket) noexcept
{
	if (State && Ticket != 0)
	{
		const std::size_t Slot = State->Find(Ticket);
		if (Slot != State->Batches.size())
		{
			FVisionTransmittanceBatch& Batch = State->Batches[Slot];
			Batch.bIsCancelling = true;
			State->CancelChildren(Batch);
		}
	}
}
} // namespace Nexus::Vision
