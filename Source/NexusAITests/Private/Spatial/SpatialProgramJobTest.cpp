#include "Spatial/SpatialProgramJob.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include <algorithm>
#include <array>

#if defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST)
#include <cstdio>
#elif WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#if defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST) || WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Spatial::Tests
{
namespace
{
constexpr FSpatialRevision Revision{{1, 1}, 1, 1, 1};

template <typename Check>
bool VerifySpatialProgramJob(Check&& Expect)
{
	const std::array Inputs{
		FSpatialProgramInputSlot{91, ESpatialProgramInputKind::PointSet},
		FSpatialProgramInputSlot{92, ESpatialProgramInputKind::Point},
	};
	const std::array Branches{FSpatialProgramBranch{0, 7}, FSpatialProgramBranch{7, 1}};
	const std::array Stages{
		FSpatialProgramStage{.Id = 1, .Op = ESpatialProgramOp::GeneratePointSet, .Input = 0},
		FSpatialProgramStage{.Id = 2, .Op = ESpatialProgramOp::Deduplicate, .A = 0.01},
		FSpatialProgramStage{.Id = 3, .Op = ESpatialProgramOp::MeasureDistance, .Input = 1, .Metric = 0},
		FSpatialProgramStage{.Id = 4, .Op = ESpatialProgramOp::BeginNot},
		FSpatialProgramStage{.Id = 5, .Op = ESpatialProgramOp::FilterRange, .Metric = 0, .A = 7.0, .B = 9.0},
		FSpatialProgramStage{.Id = 6, .Op = ESpatialProgramOp::EndGroup},
		FSpatialProgramStage{.Id = 7, .Op = ESpatialProgramOp::Score, .Metric = 0, .bInverse = true, .A = 0.0, .B = 10.0, .C = 1.0},
		FSpatialProgramStage{.Id = 8, .Op = ESpatialProgramOp::GeneratePoint, .Input = 1}
	};
	FSpatialProgramDefinition Definition;
	Definition.Id = 52;
	Definition.Revision = 8;
	Definition.ResultLimit = 2;
	Definition.Inputs = Inputs;
	Definition.Branches = Branches;
	Definition.Stages = Stages;

	FSpatialProgramLease Cooked;
	FSpatialProgramLease Decoded;
	if (!Expect(FSpatialProgram::Cook(Definition, Cooked).Status == ESpatialStatus::Ready &&
		FSpatialProgram::Decode(Cooked->GetBytes(), Decoded).Status == ESpatialStatus::Ready,
		"Cook and decode the authored query"))
	{
		return false;
	}
	FSpatialProgramJob Job;
	if (!Expect(Job.Prepare() == ESpatialStatus::Ready, "Prepare the bounded query scratch"))
	{
		return false;
	}
	std::array Points{FSpatialPoint{3.0}, FSpatialPoint{3.0}, FSpatialPoint{-3.0}, FSpatialPoint{8.0}};
	std::array Values{
		FSpatialProgramInputValue{.Id = 91, .Kind = ESpatialProgramInputKind::PointSet, .Points = Points},
		FSpatialProgramInputValue{.Id = 92, .Kind = ESpatialProgramInputKind::Point}
	};
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FSpatialProgramRequest Request{Decoded, Revision, {}, Values, true};
	if (!Expect(Job.Begin(nullptr, Request) == ESpatialStatus::Pending, "Submit the decoded query"))
	{
		return false;
	}
	Points.fill({8.0});
	FSpatialProgramResult Result;
	ESpatialStatus Status = ESpatialStatus::Pending;
	for (int Step = 0; Step < 1000 && Status == ESpatialStatus::Pending; ++Step)
	{
		Status = Job.Advance(Revision, 1, Result);
	}
	Expect(Status == ESpatialStatus::Ready && Result.Branch == 0 && Result.Count == 2 &&
		Result.Rows[0].Point.X == 3.0 && Result.Rows[1].Point.X == -3.0 &&
		Result.Rows[0].Id < Result.Rows[1].Id && Result.Rows[0].Score == Result.Rows[1].Score,
		"Copied points, deduplication, Not filters, and stable ties survive sliced execution");
	const auto Diagnostics = Job.GetDiagnostics();
	Expect(std::ranges::any_of(Diagnostics, [](const FSpatialProgramCandidateDiagnostic& Item)
	{
		return Item.Candidate.Point.X == 8.0 && Item.RejectedStageId != 0 && !Item.bSelected;
	}), "Rejected candidates carry an authored stage ID");
	Expect(std::ranges::any_of(Diagnostics, [](const FSpatialProgramCandidateDiagnostic& Item)
	{
		return Item.bSelected && !Item.Contributions.empty() && Item.Contributions[0].StageId == 7;
	}), "Ranked candidates carry authored score contributions");

	if (!Expect(Job.Begin(nullptr, Request) == ESpatialStatus::Pending, "The same prepared job accepts a fresh context"))
	{
		return false;
	}
	Status = ESpatialStatus::Pending;
	for (int Step = 0; Step < 1000 && Status == ESpatialStatus::Pending; ++Step)
	{
		Status = Job.Advance(Revision, 4, Result);
	}
	Expect(Status == ESpatialStatus::Ready && Result.Branch == 1 && Result.Count == 1 && Result.Rows[0].GeneratorId == 8,
		"Fallback runs when the first branch has no matches");
	Expect(Before == RuntimeSupport::FFallibleAllocation::AllocationAttempts(), "Accepted runs allocate no fallible scratch or output storage");
	return true;
}

class FPendingVisibility final : public ISpatialProgramProvider
{
public:
	ESpatialStatus Begin(const FSpatialProgramWork&, std::uint64_t& Ticket, FSpatialProgramWorkResult&) noexcept override
	{
		Ticket = 37;
		bIssued = true;
		return ESpatialStatus::Pending;
	}

	ESpatialStatus Poll(std::uint64_t Ticket, FSpatialProgramWorkResult&) noexcept override
	{
		if (Ticket != 37 || !bIssued)
		{
			return ESpatialStatus::InvalidInput;
		}
		if (!bCancelled || PollsAfterCancel++ == 0)
		{
			return ESpatialStatus::Pending;
		}
		bIssued = false;
		return ESpatialStatus::Cancelled;
	}

	void RequestCancel(std::uint64_t Ticket) noexcept override
	{
		bCancelled = Ticket == 37;
	}

	bool bIssued = false;
	bool bCancelled = false;
	int PollsAfterCancel = 0;
};

template <typename Check>
bool VerifySpatialProgramCancel(Check&& Expect)
{
	const std::array Inputs{FSpatialProgramInputSlot{94, ESpatialProgramInputKind::Point}};
	const std::array Branches{FSpatialProgramBranch{0, 3}};
	const std::array Stages{
		FSpatialProgramStage{.Id = 1, .Op = ESpatialProgramOp::GeneratePoint, .Input = 0},
		FSpatialProgramStage{.Id = 2, .Op = ESpatialProgramOp::MeasureVisibility, .Input = 0, .Metric = 0},
		FSpatialProgramStage{.Id = 3, .Op = ESpatialProgramOp::FilterRange, .Metric = 0, .A = 0.0, .B = 1.0}
	};
	FSpatialProgramDefinition Definition{53, 1};
	Definition.Inputs = Inputs;
	Definition.Branches = Branches;
	Definition.Stages = Stages;
	FSpatialProgramLease Program;
	FSpatialProgramJob Job;
	if (!Expect(FSpatialProgram::Cook(Definition, Program).Status == ESpatialStatus::Ready &&
		Job.Prepare() == ESpatialStatus::Ready, "Prepare a query that requests visibility"))
	{
		return false;
	}
	FPendingVisibility Provider;
	const std::array Values{FSpatialProgramInputValue{.Id = 94, .Point = {4.0}}};
	const FSpatialProgramRequest Request{Program, Revision, {}, Values};
	if (!Expect(Job.Begin(&Provider, Request) == ESpatialStatus::Pending, "Begin the visibility query"))
	{
		return false;
	}
	FSpatialProgramResult Result;
	Result.DefinitionId = 999;
	ESpatialStatus Status = Job.Advance(Revision, 64, Result);
	Expect(Status == ESpatialStatus::Pending && Provider.bIssued, "Visibility acquires a live provider ticket");
	Job.RequestCancel();
	for (int Step = 0; Step < 20 && Status == ESpatialStatus::Pending; ++Step)
	{
		Status = Job.Advance(Revision, 0, Result);
	}
	Expect(Status == ESpatialStatus::Cancelled && Provider.bCancelled && !Provider.bIssued &&
		Provider.PollsAfterCancel >= 2 && Result.DefinitionId == 999,
		"Zero-quota steps drain cancellation without publishing results");
	return true;
}
}

#if defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST)
bool RunSpatialProgramJobTests()
{
	bool bPassed = true;
	const auto Check = [&bPassed](bool bCondition, const char* Message)
	{
		if (!bCondition)
		{
			std::fprintf(stderr, "%s\n", Message);
			bPassed = false;
		}
		return bCondition;
	};
	VerifySpatialProgramJob(Check);
	VerifySpatialProgramCancel(Check);
	return bPassed;
}
#else
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramJobTest, "NexusAI.Spatial.Program.Job",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramJobTest::RunTest(const FString&)
{
	const auto Check = [this](bool bCondition, const char* Message)
	{
		return TestTrue(UTF8_TO_TCHAR(Message), bCondition);
	};
	const bool bJob = VerifySpatialProgramJob(Check);
	const bool bCancel = VerifySpatialProgramCancel(Check);
	return bJob && bCancel;
}
#endif
}
#endif
