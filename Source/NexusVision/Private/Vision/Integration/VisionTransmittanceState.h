#pragma once

#include "Vision/Integration/VisionTransmittancePort.h"
#include "Foliage/TransmittancePort.h"
#include "Integration/VisionTransmittanceBatch.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Vision
{
class FVisionTransmittanceState
{
public:
	[[nodiscard]] static EVisionStatus MeasurePreparation(const FVisionTransmittanceLimits&, FVisionPortPreparation&) noexcept;
	[[nodiscard]] EVisionStatus Resize(const FVisionTransmittanceLimits& Settings) noexcept;
	[[nodiscard]] std::size_t Find(FVisionSequence Ticket) const noexcept;
	[[nodiscard]] bool CopySequences(std::size_t Slot, std::span<const FVisionRayRequest> Requests) noexcept;
	void SubmitMedia(std::size_t Slot, std::span<const FVisionRayRequest> Requests) noexcept;
	void PollChildren(std::size_t Slot) noexcept;
	void CancelChildren(FVisionTransmittanceBatch& Batch) noexcept;
	void Join(std::size_t Slot, std::span<FVisionRayResult> Results) noexcept;

	IVisionRayPort* Solid = nullptr;
	Foliage::ITransmittancePort* Media = nullptr;
	FVisionTransmittanceAdmission Admission{};
	FVisionTransmittanceLimits Limits{};
	FVisionTransmittanceStats Stats{};
	RuntimeSupport::FBuffer<FVisionTransmittanceBatch> Batches{};

private:
	[[nodiscard]] FVisionRayResult JoinRay(std::size_t Slot, FVisionSequence Sequence, std::span<const FVisionRayResult> SolidResults,
										   std::span<const Foliage::FTransmittanceResult> MediaResults) noexcept;
	void PollSolid(FVisionTransmittanceBatch& Batch, std::span<FVisionRayResult> Results,
				   std::span<const FVisionSequence> Expected) noexcept;
	void PollMedia(FVisionTransmittanceBatch& Batch, std::span<Foliage::FTransmittanceResult> Results) noexcept;
	void CancelSolid(FVisionTransmittanceBatch& Batch) noexcept;
	void CancelMedia(FVisionTransmittanceBatch& Batch) noexcept;
	[[nodiscard]] static bool HasUsefulClear(std::span<const FVisionRayResult> Results, std::span<const FVisionSequence> Expected) noexcept;
	[[nodiscard]] static bool SolidLess(const FVisionRayResult& A, const FVisionRayResult& B) noexcept;
	[[nodiscard]] static bool MediaLess(const Foliage::FTransmittanceResult& A, const Foliage::FTransmittanceResult& B) noexcept;
	static void Count(std::uint64_t& Counter) noexcept;

	RuntimeSupport::FBuffer<FVisionSequence> Sequences{};
	RuntimeSupport::FBuffer<FVisionRayResult> SolidScratch{};
	RuntimeSupport::FBuffer<Foliage::FTransmittanceResult> MediaScratch{};
	RuntimeSupport::FBuffer<Foliage::FTransmittanceQuery> QueryScratch{};
};
} // namespace Nexus::Vision
