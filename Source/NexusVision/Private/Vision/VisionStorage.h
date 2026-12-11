#pragma once

#include "Detection/VisPair.h"
#include "Scheduling/BatchSlot.h"
#include "Scheduling/RayDue.h"
#include "Vision/Data/Enums/VisionStatus.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Vision/Data/Structs/VisionRayRequest.h"
#include "Vision/Data/Structs/VisionRayResult.h"
#include "Vision/Data/Structs/VisionTransition.h"
#include <array>
#include <vector>

namespace Nexus::Vision
{
class IVisionRayPort;
struct FCandidateView;

class FVisionStorage
{
public:
	[[nodiscard]] EVisionStatus Prepare(const FVisionProfile& Settings);
	[[nodiscard]] EVisionStatus ValidateFrame(const FVisionFrame& Frame, const IVisionRayPort& Port) const noexcept;
	void Gather(const FVisionFrame& Frame) noexcept;
	void Select(const FVisionFrame& Frame) noexcept;
	void Advance(const FVisionFrame& Frame, FVisionObservationId& NextObservation) noexcept;
	void Publish(const FVisionFrame& Frame, FVisionObservationId& NextObservation) noexcept;
	void Poll(FVisionTimeUs NowUs, IVisionRayPort& Port, FVisionTiming* Timing) noexcept;
	void Plan(FVisionTimeUs NowUs, FVisionTiming* Timing) noexcept;
	[[nodiscard]] EVisionStatus Submit(
		const FVisionFrame& Frame, IVisionRayPort& Port, FVisionSequence& NextSequence) noexcept;
	void RecordInsights() const noexcept;

	FVisionProfile Profile{};
	FVisionCounters Counters{};
	FVisionFrameId LastFrame = 0;
	FVisionTimeUs LastTime = 0;
	std::size_t ReservedBytes = 0;
	IVisionRayPort* BoundPort = nullptr;
	bool bIsShuttingDown = false;
	std::vector<FVisionObservation> Observations;
	std::vector<FVisionTransition> Transitions;

private:
	static constexpr std::size_t StageSteps = 4;
	static constexpr std::size_t MaxTransitionsPerPair = StageSteps * 2 + 2;

	[[nodiscard]] static bool IsValidProfile(const FVisionProfile& Settings) noexcept;
	[[nodiscard]] bool ResizeStorage();
	[[nodiscard]] static bool IsValidObserver(const FVisionObserver& Observer) noexcept;
	[[nodiscard]] bool EvaluateCandidate(
		FCandidate& Candidate, const FCandidateView& View, const FVisionTarget& Target) const noexcept;
	[[nodiscard]] FVisionPointMask FindAvailablePoints(
		const FCandidateView& View, const FVisionTarget& Target) const noexcept;
	void GatherObserver(const FVisionFrame& Frame, std::size_t Index, bool bIsEngaged) noexcept;
	[[nodiscard]] static bool CandidateIsBetter(const FCandidate& Lhs, const FCandidate& Rhs) noexcept;
	[[nodiscard]] static bool CandidateKeyLess(const FCandidate& Lhs, const FCandidate& Rhs) noexcept;
	void InsertCandidate(const FCandidate& Candidate) noexcept;
	void Reconcile(const FVisionFrame& Frame) noexcept;
	void RetirePair(std::size_t Slot, FVisionTimeUs NowUs) noexcept;
	void AttachPair(FCandidate& Candidate, const FVisionFrame& Frame) noexcept;
	void UpdatePair(const FCandidate& Candidate, FVisionTimeUs NowUs) noexcept;
	void SetStage(FVisPair& Pair, EVisionStage Stage, double AtUs, FVisionObservationId& NextObservation) noexcept;
	[[nodiscard]] double ComputeVisibility(const FVisPair& Pair, double AtUs, double& NextExpiry) const noexcept;
	[[nodiscard]] FVisionObservation MakeObservation(const FVisPair& Pair, double AtUs) const noexcept;
	void AdvancePair(FVisPair& Pair, double BeginUs, double EndUs, FVisionObservationId& NextObservation) noexcept;
	[[nodiscard]] bool CanPromote(const FVisPair& Pair, double Visibility) const noexcept;
	[[nodiscard]] bool TryStageChange(
		FVisPair& Pair, double AtUs, double Visibility, FVisionObservationId& NextObservation) noexcept;
	[[nodiscard]] double Integrate(FVisPair& Pair, double BeginUs, double Boundary, double Visibility,
		FVisionObservationId& NextObservation) noexcept;

	void ApplyBatch(
		std::span<const FVisionRayRequest> Requests, std::span<FVisionRayResult> Results, FVisionTimeUs NowUs) noexcept;
	void ApplyResult(const FVisionRayRequest& Request, const FVisionRayResult& Result, FVisionTimeUs NowUs) noexcept;
	[[nodiscard]] FRayDue BuildDue(std::size_t Slot) const noexcept;
	[[nodiscard]] FVisionTimeUs GetRefresh(const FVisPair& Pair) const noexcept;
	[[nodiscard]] FVisionTimeUs GetInitialRefreshDelay(const FVisPair& Pair) const noexcept;
	[[nodiscard]] static bool ReserveLess(const FRayDue& Lhs, const FRayDue& Rhs) noexcept;
	[[nodiscard]] static bool PriorityLess(const FRayDue& Lhs, const FRayDue& Rhs) noexcept;
	[[nodiscard]] static bool ResultSequenceLess(const FVisionRayResult& Lhs, const FVisionRayResult& Rhs) noexcept;
	[[nodiscard]] bool PollBatch(
		std::size_t Slot, FVisionTimeUs NowUs, IVisionRayPort& Port, FVisionTiming* Timing) noexcept;
	void FillRequests(const FVisionFrame& Frame, FVisionSequence Ticket, std::span<FVisionRayRequest> Buffer,
		bool bIsReserve, std::size_t& Count) noexcept;
	void BookkeepRays(FVisionTimeUs NowUs, std::span<const FVisionRayRequest> Requests) noexcept;
	void AccountDeadline(FVisPair& Pair, FVisionTimeUs NowUs, bool bIsCompleted) noexcept;

	std::array<double, 3> Cosines{};
	std::size_t CandidateStride = 0;
	std::size_t InFlightHighWater = 0;
	std::vector<FCandidate> Gathered;
	std::vector<FCandidate> Top;
	std::vector<std::size_t> TopCounts;
	std::vector<FCandidate> Selected;
	std::vector<FVisPair> Pairs;
	std::vector<std::size_t> Active;
	std::vector<std::size_t> Free;
	std::vector<FRayDue> Due;
	std::vector<std::size_t> BatchOrder;
	std::vector<std::size_t> FreeBatches;
	std::vector<FBatchSlot> Batches;
	std::vector<FVisionRayRequest> Requests;
	std::vector<FVisionRayResult> ResultScratch;
};
}
