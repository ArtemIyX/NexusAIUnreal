#pragma once

#include "Spatial/SpatialProgram.h"
#include "Spatial/SpatialRevision.h"
#include <array>

namespace Nexus::Spatial
{
struct FSpatialProgramWork
{
	ESpatialProgramOp Op = ESpatialProgramOp::Project;
	FSpatialRevision Revision;
	FSpatialPoint Origin, Candidate, Context;
	double A = 0.0, B = 0.0, C = 0.0;
	std::uint32_t ExtensionId = 0;
	std::uint16_t ExtensionVersion = 0, SearchNodeLimit = 0;
};

struct FSpatialProgramWorkResult
{
	FSpatialPoint Point;
	double Value = 0.0;
	std::uint16_t SearchNodesUsed = 0;
	bool bAvailable = true;
};

class ISpatialProgramProvider
{
public:
	virtual ~ISpatialProgramProvider() = default;
	[[nodiscard]] virtual bool Supports(ESpatialProgramOp, std::uint32_t = 0, std::uint16_t = 0) const noexcept { return true; }
	// Pending transfers a nonzero ticket; all other statuses leave no work in flight.
	[[nodiscard]] virtual ESpatialStatus Begin(const FSpatialProgramWork& Work, std::uint64_t& Ticket,
		FSpatialProgramWorkResult& Out) noexcept = 0;
	[[nodiscard]] virtual ESpatialStatus Poll(std::uint64_t Ticket, FSpatialProgramWorkResult& Out) noexcept = 0;
	virtual void RequestCancel(std::uint64_t Ticket) noexcept = 0;
};

struct FSpatialProgramInputValue
{
	std::uint32_t Id = 0;
	ESpatialProgramInputKind Kind = ESpatialProgramInputKind::Point;
	FSpatialPoint Point;
	std::span<const FSpatialPoint> Points;
	double Scalar = 0.0;
};

struct FSpatialProgramRequest
{
	FSpatialProgramLease Program;
	FSpatialRevision Revision;
	FSpatialPoint Origin;
	std::span<const FSpatialProgramInputValue> Inputs;
	bool bCollectDiagnostics = false;
};

struct FSpatialProgramCandidate
{
	std::uint32_t Id = 0;
	std::uint32_t GeneratorId = 0;
	FSpatialPoint Point;
	double Score = 0.0;
};

struct FSpatialProgramContribution
{
	std::uint32_t StageId = 0;
	double Raw = 0.0;
	double Normalized = 0.0;
	double Weighted = 0.0;
};

struct FSpatialProgramCandidateDiagnostic
{
	FSpatialProgramCandidate Candidate;
	std::uint32_t RejectedStageId = 0;
	std::uint16_t Branch = 0;
	bool bSelected = false;
	std::span<const FSpatialProgramContribution> Contributions;
	bool bContributionsTruncated = false;
};

struct FSpatialProgramResult
{
	std::uint64_t DefinitionId = 0, DefinitionRevision = 0;
	std::uint16_t Branch = 0;
	std::uint16_t Count = 0;
	std::array<FSpatialProgramCandidate, FSpatialProgramLimits::MaxResults> Rows{};
};

class NEXUSSPATIAL_API FSpatialProgramJob
{
public:
	FSpatialProgramJob() noexcept;
	~FSpatialProgramJob();
	FSpatialProgramJob(const FSpatialProgramJob&) = delete;
	FSpatialProgramJob& operator=(const FSpatialProgramJob&) = delete;

	[[nodiscard]] ESpatialStatus Prepare() noexcept;
	// Copies the context upon acceptance. Keep the provider and job alive until terminal.
	[[nodiscard]] ESpatialStatus Begin(ISpatialProgramProvider* Provider, const FSpatialProgramRequest& Request) noexcept;
	// Progresses at most WorkQuota steps. Polls a retained ticket even at zero quota.
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, std::size_t WorkQuota, FSpatialProgramResult& Out) noexcept;
	void RequestCancel() noexcept;
	// Diagnostics are owned by the job and are valid until its next accepted Begin.
	[[nodiscard]] std::span<const FSpatialProgramCandidateDiagnostic> GetDiagnostics() const noexcept;

private:
	struct FState;
	RuntimeSupport::TUnique<FState> State;
};
}
