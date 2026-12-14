#pragma once

#include "SpatialQueryCandidate.h"
#include "SpatialQueryRayBlock.h"
#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialQueryJob.h"
#include <array>

namespace Nexus::Spatial
{
class FSpatialQueryJobData
{
public:
	[[nodiscard]] ESpatialStatus Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialQueryRequest& Input) noexcept;
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, std::size_t DispatchRayQuota, FSpatialQueryResult& Out) noexcept;
	void Stop(ESpatialStatus Reason) noexcept;

	ESpatialQueryStage Stage = ESpatialQueryStage::Idle;
	FSpatialQueryStats Stats;

private:
	friend class FSpatialQueryServiceState;
	friend class FSpatialQueryWorkState;
	[[nodiscard]] ESpatialStatus BeginPrepared(const FSpatialQueryRequest& Input, class FSpatialQueryDiagnosticsPublicationPool* Pool) noexcept;
	void Initialize(const FSpatialQueryRequest& Input, RuntimeSupport::TShared<FSpatialQueryDiagnostics> Capture) noexcept;
	[[nodiscard]] ESpatialStatus BeginAsyncGenerate() noexcept;
	[[nodiscard]] FSpatialProjection PrepareAsyncProjection() noexcept;
	[[nodiscard]] ESpatialStatus AcceptAsyncProjection(ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept;
	void BuildRingProjections() noexcept;
	void BuildOverwatchProjections() noexcept;
	[[nodiscard]] ESpatialStatus AcceptRingProjection(FSpatialQueryCandidate Candidate, const FSpatialProjection& Projection,
		ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept;
	[[nodiscard]] ESpatialStatus AcceptOverwatchProjection(FSpatialQueryCandidate Candidate, const FSpatialProjection& Projection,
		ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept;
	[[nodiscard]] static ESpatialStatus ValidateInput(const FSpatialQueryRequest& Input, bool bNeedsResolvedContext) noexcept;
	[[nodiscard]] FSpatialReachabilityRequest BuildNavigationRequest() noexcept;
	[[nodiscard]] ESpatialStatus AcceptNavigation(ESpatialStatus Status, std::span<const FSpatialPathResult> Results, bool bCountSearch = true) noexcept;
	[[nodiscard]] ESpatialStatus Generate() noexcept;
	[[nodiscard]] ESpatialStatus CollectCover() noexcept;
	[[nodiscard]] ESpatialStatus CollectRing() noexcept;
	[[nodiscard]] ESpatialStatus CollectOverwatch() noexcept;
	[[nodiscard]] ESpatialStatus ProjectOverwatch(FSpatialQueryCandidate Candidate) noexcept;
	void ConfigureOverwatch() noexcept;
	[[nodiscard]] ESpatialStatus Append(const FSpatialQueryCandidate& Candidate) noexcept;
	[[nodiscard]] ESpatialStatus SearchNavigation() noexcept;
	void ScoreNavigation(FSpatialQueryCandidate& Candidate) const noexcept;
	[[nodiscard]] ESpatialStatus RunRays(std::size_t DispatchRayQuota) noexcept;
	[[nodiscard]] ESpatialStatus PollPacket() noexcept;
	[[nodiscard]] ESpatialStatus PreparePacket() noexcept;
	[[nodiscard]] ESpatialStatus DispatchSlice(std::size_t DispatchRayQuota) noexcept;
	void ResolvePacketPrefix() noexcept;
	void ResetPacket() noexcept;
	[[nodiscard]] ESpatialStatus BuildBlock(std::size_t CandidateIndex, FSpatialQueryRayBlock& Block) noexcept;
	[[nodiscard]] ESpatialStatus BuildOverwatchBlock(FSpatialQueryRayBlock& Block) const noexcept;
	[[nodiscard]] ESpatialQueryDisposition ResolveOverwatchBlock(const FSpatialQueryRayBlock& Block,
		std::span<const FSpatialRayHit> Results, FSpatialQueryRow& Out) const noexcept;
	[[nodiscard]] ESpatialStatus AddPeek(const FSpatialQueryCandidate& Candidate, ESpatialQueryPose Pose, FSpatialQueryRayBlock& Block) noexcept;
	[[nodiscard]] bool CouldRank(const FSpatialQueryCandidate& Candidate) const noexcept;
	[[nodiscard]] ESpatialQueryDisposition ResolveBlock(const FSpatialQueryRayBlock& Block, std::span<const FSpatialRayHit> Hits,
		FSpatialQueryRow& Out) const noexcept;
	void Rank(const FSpatialQueryRow& Row) noexcept;
	[[nodiscard]] std::size_t RecordCandidate(const FSpatialQueryKey& Key, const FSpatialNavLocation& Location) noexcept;
	void RecordDisposition(std::size_t Index, ESpatialQueryDisposition Disposition) noexcept;
	void RecordNavigation(const FSpatialQueryCandidate& Candidate) noexcept;
	void RecordBlock(const FSpatialQueryRayBlock& Block, std::span<const FSpatialRayHit> Results,
		ESpatialQueryDisposition Disposition, const FSpatialQueryRow& Row) noexcept;
	void RecordPruned() noexcept;
	void PublishDiagnostics() noexcept;
	[[nodiscard]] ESpatialStatus Finish(ESpatialStatus Status, FSpatialQueryResult& Out) noexcept;

	[[nodiscard]] static bool OrderCandidates(const FSpatialQueryCandidate& A, const FSpatialQueryCandidate& B) noexcept;
	[[nodiscard]] static bool Precedes(const FSpatialQueryRow& A, const FSpatialQueryRow& B) noexcept;
	[[nodiscard]] static bool PrecedesOverwatch(const FSpatialQueryRow& A, const FSpatialQueryRow& B) noexcept;
	[[nodiscard]] static double Distance(const FSpatialPoint& A, const FSpatialPoint& B) noexcept;
	[[nodiscard]] static bool IsPositionValid(const FSpatialPoint& Point) noexcept;

	struct FPeekProjectionResult
	{
		FSpatialNavLocation Location;
		ESpatialStatus Status = ESpatialStatus::Pending;
		bool bKnown = false;
	};
	std::array<std::array<FPeekProjectionResult, 2>, FSpatialQueryLimits::MaxCandidates> PeekResults{};
	FSpatialProjection PeekProjection;
	std::size_t PeekCandidate = 0, PeekSide = 0, BuildingCandidate = 0;
	bool bNeedsPeek = false, bPacketBuilding = false;
	std::array<FSpatialQueryCandidate, FSpatialQueryLimits::MaxCandidates> ProjectionCandidates{};
	std::size_t ProjectionCount = 0;
	std::size_t ProjectionCursor = 0;
	bool bProjectionPrepared = false;
	FSpatialQueryRequest Request;
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Excluded;
	std::array<FSpatialObservationSample, FSpatialOverwatchDefinition::MaxSamples> ObservationSamples;
	std::array<FSpatialQueryCandidate, FSpatialQueryLimits::MaxCandidates> Candidates;
	std::array<FSpatialNavLocation, FSpatialQueryLimits::MaxCandidates> Destinations;
	std::array<FSpatialPathResult, FSpatialQueryLimits::MaxCandidates> Paths;
	std::array<FSpatialQueryRayBlock, FSpatialQueryLimits::MaxPacketCandidates> Blocks;
	std::array<FSpatialRay, FSpatialLimits::MaxRays> Rays;
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> Hits;
	FSpatialQueryResult Result;
	RuntimeSupport::TShared<FSpatialQueryDiagnostics> Diagnostics;
	INavQuery* Navigation = nullptr;
	IPhysicsQuery* Physics = nullptr;
	FSpatialTicket Ticket;
	ESpatialStatus StopReason = ESpatialStatus::Pending;
	std::size_t CandidateCount = 0;
	std::size_t Cursor = 0;
	std::size_t PacketCount = 0;
	std::size_t PacketRays = 0;
	std::size_t InFlightRays = 0;
	std::size_t ReceivedRays = 0;
	std::size_t ScoredRays = 0;
	std::size_t ScoredBlocks = 0;
	double WeightTotal = 1.0;
};
}
