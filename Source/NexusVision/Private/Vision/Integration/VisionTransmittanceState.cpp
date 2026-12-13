#include "Integration/VisionTransmittanceState.h"
#include "VisionTrace.h"
#include <algorithm>
#include <array>
#include <limits>

namespace Nexus::Vision
{
EVisionStatus FVisionTransmittanceState::MeasurePreparation(const FVisionTransmittanceLimits& Settings,
															FVisionPortPreparation& Out) noexcept
{
	if (!Settings.MaxOutstandingBatches || !Settings.MaxRaysPerBatch)
	{
		return EVisionStatus::InvalidInput;
	}
	constexpr std::size_t HeaderBytes = sizeof(FVisionTransmittanceState) + sizeof(FVisionTransmittancePort);
	constexpr std::size_t PerRay = sizeof(FVisionSequence) + sizeof(FVisionRayResult) + sizeof(Foliage::FTransmittanceResult);
	if (Settings.MaxReservedBytes < HeaderBytes)
	{
		return EVisionStatus::CapacityExceeded;
	}
	std::size_t Available = Settings.MaxReservedBytes - HeaderBytes;
	if (Settings.MaxOutstandingBatches > Available / sizeof(FVisionTransmittanceBatch) ||
		Settings.MaxOutstandingBatches > RuntimeSupport::FBuffer<FVisionTransmittanceBatch>::max_size())
	{
		return EVisionStatus::CapacityExceeded;
	}
	Available -= Settings.MaxOutstandingBatches * sizeof(FVisionTransmittanceBatch);
	if (Settings.MaxRaysPerBatch > Available / sizeof(Foliage::FTransmittanceQuery) ||
		Settings.MaxRaysPerBatch > RuntimeSupport::FBuffer<Foliage::FTransmittanceQuery>::max_size())
	{
		return EVisionStatus::CapacityExceeded;
	}
	Available -= Settings.MaxRaysPerBatch * sizeof(Foliage::FTransmittanceQuery);
	if (Settings.MaxOutstandingBatches > Available / PerRay / Settings.MaxRaysPerBatch)
	{
		return EVisionStatus::CapacityExceeded;
	}

	const std::size_t Slots = Settings.MaxOutstandingBatches * Settings.MaxRaysPerBatch;
	if (Slots > std::min({RuntimeSupport::FBuffer<FVisionSequence>::max_size(), RuntimeSupport::FBuffer<FVisionRayResult>::max_size(),
						  RuntimeSupport::FBuffer<Foliage::FTransmittanceResult>::max_size()}))
	{
		return EVisionStatus::CapacityExceeded;
	}
	Available -= Slots * PerRay;
	Out = {Settings.MaxReservedBytes - Available, 6};
	return EVisionStatus::Ok;
}
EVisionStatus FVisionTransmittanceState::Resize(const FVisionTransmittanceLimits& Settings) noexcept
{
	FVisionPortPreparation Preparation;
	const auto Status = MeasurePreparation(Settings, Preparation);
	if (Status != EVisionStatus::Ok)
	{
		return Status;
	}
	const std::size_t Slots = Settings.MaxOutstandingBatches * Settings.MaxRaysPerBatch;
	if (!Batches.TryResize(Settings.MaxOutstandingBatches) || !Sequences.TryResize(Slots) || !SolidScratch.TryResize(Slots) ||
		!MediaScratch.TryResize(Slots) || !QueryScratch.TryResize(Settings.MaxRaysPerBatch))
	{
		return EVisionStatus::AllocationFailure;
	}
	Limits = Settings;
	Stats.ReservedBytes = Preparation.ReservedBytes;
	return EVisionStatus::Ok;
}

std::size_t FVisionTransmittanceState::Find(const FVisionSequence Ticket) const noexcept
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

bool FVisionTransmittanceState::CopySequences(const std::size_t Slot, const std::span<const FVisionRayRequest> Requests) noexcept
{
	std::span<FVisionSequence> Range(Sequences.data() + Slot * Limits.MaxRaysPerBatch, Requests.size());
	for (std::size_t Index = 0; Index < Requests.size(); ++Index)
	{
		Range[Index] = Requests[Index].Sequence;
	}
	std::sort(Range.begin(), Range.end());
	return Range.front() != 0 && std::adjacent_find(Range.begin(), Range.end()) == Range.end();
}

void FVisionTransmittanceState::SubmitMedia(const std::size_t Slot, const std::span<const FVisionRayRequest> Requests) noexcept
{
	NEXUS_VISION_SCOPE(NexusFoliage_MediaAdmission);
	FVisionTransmittanceBatch& Batch = Batches[Slot];
	if (Batch.Revision == 0 || Admission.Frame == 0)
	{
		return;
	}
	for (std::size_t Index = 0; Index < Requests.size(); ++Index)
	{
		const FVisionRayRequest& Ray = Requests[Index];
		if (Ray.SubmitFrame != Admission.Frame || Ray.SampleUs != Admission.SampleUs)
		{
			return;
		}
		const Foliage::ETransmittanceTier Tier =
			Ray.Tier == EVisionTier::Far ? Foliage::ETransmittanceTier::Far : Foliage::ETransmittanceTier::Near;
		QueryScratch[Index] = {
			Ray.Sequence, Batch.Revision, Ray.SampleUs, {Ray.From.X, Ray.From.Y, Ray.From.Z}, {Ray.To.X, Ray.To.Y, Ray.To.Z}, Tier};
	}
	const Foliage::ETransmittanceSubmitStatus Status =
		Media->Submit(Batch.Ticket, std::span<const Foliage::FTransmittanceQuery>(QueryScratch.data(), Batch.Count));
	Batch.bIsMediaPending = Status == Foliage::ETransmittanceSubmitStatus::Accepted;
	Batch.bIsMediaSaturated = Status == Foliage::ETransmittanceSubmitStatus::Capacity;
}

void FVisionTransmittanceState::Count(std::uint64_t& Counter) noexcept
{
	if (Counter != std::numeric_limits<std::uint64_t>::max())
	{
		++Counter;
	}
}
} // namespace Nexus::Vision
