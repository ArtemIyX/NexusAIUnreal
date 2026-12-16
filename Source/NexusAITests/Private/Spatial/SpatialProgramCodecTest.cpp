#include "Spatial/SpatialProgram.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <limits>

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
template <typename Check>
bool VerifySpatialProgramCodec(Check&& Expect)
{
	const std::array Inputs{
		FSpatialProgramInputSlot{91, ESpatialProgramInputKind::Point},
		FSpatialProgramInputSlot{92, ESpatialProgramInputKind::PointSet}
	};
	const std::array Branches{FSpatialProgramBranch{0, 6}, FSpatialProgramBranch{6, 1}};
	std::array Stages{
		FSpatialProgramStage{.Id = 12, .Op = ESpatialProgramOp::GenerateRing, .Input = 0, .Count = 8, .A = 5.0},
		FSpatialProgramStage{.Id = 18, .Op = ESpatialProgramOp::MeasureDistance, .Input = 1, .Metric = 0},
		FSpatialProgramStage{.Id = 16, .Op = ESpatialProgramOp::BeginAny},
		FSpatialProgramStage{.Id = 15, .Op = ESpatialProgramOp::FilterRange, .Metric = 0, .A = 2.0, .B = 30.0},
		FSpatialProgramStage{.Id = 19, .Op = ESpatialProgramOp::EndGroup},
		FSpatialProgramStage{.Id = 17, .Op = ESpatialProgramOp::Score, .Metric = 0, .Curve = ESpatialProgramCurve::Square,
			.bInverse = true, .A = 1.0, .B = 30.0, .C = 1.0},
		FSpatialProgramStage{.Id = 20, .Op = ESpatialProgramOp::GeneratePoint, .Input = 0}
	};
	FSpatialProgramDefinition Definition;
	Definition.Id = 51;
	Definition.Revision = 2;
	Definition.Inputs = Inputs;
	Definition.Branches = Branches;
	Definition.Stages = Stages;

	FSpatialProgramLease Cooked;
	if (!Expect(FSpatialProgram::Cook(Definition, Cooked).Status == ESpatialStatus::Ready && static_cast<bool>(Cooked),
		"Cook accepts a multi-branch query with typed inputs, a filter group, and a score"))
	{
		return false;
	}
	FSpatialProgramLease Decoded;
	if (!Expect(FSpatialProgram::Decode(Cooked->GetBytes(), Decoded).Status == ESpatialStatus::Ready && static_cast<bool>(Decoded),
		"Canonical bytes decode into a separately owned immutable program"))
	{
		return false;
	}
	Expect(std::ranges::equal(Cooked->GetBytes(), Decoded->GetBytes()), "Decode preserves the canonical bytes");
	const FSpatialProgramDefinition Copy = Decoded->GetDefinition();
	Expect(Copy.Inputs.size() == Inputs.size() && Copy.Inputs[1].Id == 92 && Copy.Branches.size() == 2 &&
		Copy.Stages[5].Curve == ESpatialProgramCurve::Square && Copy.Stages[5].bInverse, "Round-trip preserves stage configuration");

	const FSpatialProgram* Baseline = Decoded.get();
	const auto Bytes = Cooked->GetBytes();
	Expect(FSpatialProgram::Decode(Bytes.first(Bytes.size() - 1), Decoded).Status != ESpatialStatus::Ready &&
		Decoded.get() == Baseline, "Truncated payload preserves the current lease");
	std::array<std::byte, FSpatialProgramLimits::MaxBytes> Corrupt{};
	std::ranges::copy(Bytes, Corrupt.begin());
	Corrupt[0] ^= std::byte{1};
	Expect(FSpatialProgram::Decode(std::span{Corrupt}.first(Bytes.size()), Decoded).Status != ESpatialStatus::Ready &&
		Decoded.get() == Baseline, "Invalid marker preserves the current lease");
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		Expect(FSpatialProgram::Decode(Bytes, Decoded).Status == ESpatialStatus::AllocationFailure &&
			Decoded.get() == Baseline, "Decode allocation failure preserves the current lease");
	}

	Stages[5].A = std::numeric_limits<double>::quiet_NaN();
	const FSpatialProgramDiagnostic Invalid = FSpatialProgram::Cook(Definition, Decoded);
	Expect(Invalid.Status == ESpatialStatus::InvalidInput && Invalid.StageId == 17 && Decoded.get() == Baseline,
		"Bad numeric values are reported on their authored stage without publishing");
	Stages[5].A = 1.0;
	Stages[3].Metric = 1;
	Expect(FSpatialProgram::Cook(Definition, Decoded).Status == ESpatialStatus::InvalidInput && Decoded.get() == Baseline,
		"Filters cannot read a metric that the branch has not produced");
	Stages[3].Metric = 0;
	Stages[4].Op = ESpatialProgramOp::BeginAll;
	Expect(FSpatialProgram::Cook(Definition, Decoded).Status == ESpatialStatus::InvalidInput && Decoded.get() == Baseline,
		"Unbalanced nested groups are rejected");
	return true;
}
}

#if defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST)
bool RunSpatialProgramCodecTests()
{
	bool bPassed = true;
	VerifySpatialProgramCodec([&bPassed](bool bCondition, const char* Message)
	{
		if (!bCondition)
		{
			std::fprintf(stderr, "%s\n", Message);
			bPassed = false;
		}
		return bCondition;
	});
	return bPassed;
}
#else
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramCodecTest, "NexusAI.Spatial.Program.Codec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramCodecTest::RunTest(const FString&)
{
	return VerifySpatialProgramCodec([this](bool bCondition, const char* Message)
	{
		return TestTrue(UTF8_TO_TCHAR(Message), bCondition);
	});
}
#endif
}
#endif
