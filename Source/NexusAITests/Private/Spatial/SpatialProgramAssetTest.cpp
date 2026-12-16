#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AIRuntime/RuntimeSpatialProgramSession.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include <algorithm>
#include <array>

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramAssetTest, "NexusAI.Spatial.Program.Asset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramAssetTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram* Asset = NewObject<UNexusSpatialQueryProgram>();
	UNexusSpatialQueryProgram* RoundTrip = NewObject<UNexusSpatialQueryProgram>();
	Asset->QueryId = 51;
	Asset->Revision = 3;
	Asset->ResultLimit = 1;
	Asset->Inputs = {
		{91, TEXT("Lookouts"), ENexusSpatialProgramInputKind::PointSet},
		{92, TEXT("Ground reference"), ENexusSpatialProgramInputKind::Point}
	};
	FNexusSpatialProgramBranch& Branch = Asset->Branches.AddDefaulted_GetRef();
	Branch.Label = TEXT("Rank lookout height");
	FNexusSpatialProgramStage& Generate = Branch.Stages.AddDefaulted_GetRef();
	Generate.Id = 11;
	Generate.Kind = ENexusSpatialProgramStageKind::GeneratePointSet;
	Generate.InputId = 91;
	FNexusSpatialProgramStage& Height = Branch.Stages.AddDefaulted_GetRef();
	Height.Id = 12;
	Height.Kind = ENexusSpatialProgramStageKind::MeasureHeight;
	Height.InputId = 92;
	FNexusSpatialProgramStage& Score = Branch.Stages.AddDefaulted_GetRef();
	Score.Id = 13;
	Score.Kind = ENexusSpatialProgramStageKind::Score;
	Score.Maximum = 10.0;

	const FSpatialProgramDiagnostic CookedDiagnostic = Asset->RecookAuthoring();
	if (!TestTrue(FString::Printf(TEXT("Standard asset authoring cooks (status %d, stage %u)"),
		static_cast<int32>(CookedDiagnostic.Status), CookedDiagnostic.StageId), CookedDiagnostic.Status == ESpatialStatus::Ready))
	{
		return false;
	}
	FNexusSpatialProgramTestCase& Fixture = Asset->TestCases.AddDefaulted_GetRef();
	Fixture.Label = TEXT("Higher lookout wins");
	FNexusSpatialProgramTestInput& Lookouts = Fixture.Inputs.AddDefaulted_GetRef();
	Lookouts.InputId = 91;
	Lookouts.Kind = ENexusSpatialProgramInputKind::PointSet;
	Lookouts.Points = {FVector(3.0, 0.0, 3.0), FVector(6.0, 0.0, 7.0)};
	FNexusSpatialProgramTestInput& Reference = Fixture.Inputs.AddDefaulted_GetRef();
	Reference.InputId = 92;
	Fixture.bCheckWinner = true;
	Fixture.ExpectedWinner = Fixture.Inputs[0].Points.Last();
	FString FixtureReport;
	bool bPassed = Asset->RunTestCase(0, FixtureReport);
	TestTrue(FixtureReport, bPassed);
	Fixture.ExpectedWinner = Fixture.Inputs[0].Points[0];
	bPassed = Asset->RunTestCase(0, FixtureReport);
	TestFalse(TEXT("A mismatched expected winner fails the saved case"), bPassed);
	Fixture.ExpectedWinner = Fixture.Inputs[0].Points.Last();

	const FSpatialProgramLease Cooked = Asset->AcquireRevision();
	TArray<uint8> Archive;
	FObjectWriter Writer(Asset, Archive);
	FObjectReader Reader(RoundTrip, Archive);
	const FSpatialProgramLease Loaded = RoundTrip->AcquireRevision();
	if (!TestTrue(TEXT("The asset archive retains the exact portable query bytes"),
		!Writer.IsError() && !Reader.IsError() && Loaded && std::ranges::equal(Cooked->GetBytes(), Loaded->GetBytes())))
	{
		return false;
	}
	UNexusSpatialQueryProgram* Copy = DuplicateObject(Asset, GetTransientPackage());
	const FSpatialProgramLease Copied = Copy->AcquireRevision();
	TestTrue(TEXT("Duplicating the asset preserves the current immutable program"),
		Copied && std::ranges::equal(Cooked->GetBytes(), Copied->GetBytes()));

	Branch.Stages.Last().Maximum = 0.0;
	const FSpatialProgramDiagnostic Invalid = Asset->RecookAuthoring();
	TestTrue(TEXT("Invalid changes identify the stage and preserve the last valid lease"),
		Invalid.Status == ESpatialStatus::InvalidInput && Invalid.StageId == 13 && Asset->AcquireRevision().get() == Cooked.get());

	// The production host also receives raw .nspq bytes and has no access to the asset's authoring fields.
	AIRuntime::FRuntimeSpatialProgramSession Session;
	constexpr FSpatialRevision Revision{{1, 1}, 1, 1, 1};
	const std::array Points{FSpatialPoint{3.0, 0.0, 3.0}, FSpatialPoint{6.0, 0.0, 7.0}};
	const std::array Values{
		FSpatialProgramInputValue{.Id = 91, .Kind = ESpatialProgramInputKind::PointSet, .Points = Points},
		FSpatialProgramInputValue{.Id = 92, .Kind = ESpatialProgramInputKind::Point}
	};
	const FSpatialProgramRequest Request{.Revision = Revision, .Inputs = Values};
	if (!TestTrue(TEXT("The runtime accepts the bytes without a UObject query"),
		Session.Prepare({}, {}) == ESpatialStatus::Ready &&
		Session.BeginCooked(Loaded->GetBytes(), Request).Status == ESpatialStatus::Pending))
	{
		return false;
	}
	FSpatialProgramResult Result;
	ESpatialStatus Status = ESpatialStatus::Pending;
	for (int32 Step = 0; Step < 100 && Status == ESpatialStatus::Pending; ++Step)
	{
		Status = Session.Advance(Revision, 8, Result);
	}
	TestTrue(TEXT("The runtime ranks the lookout candidates from the cooked program"),
		Status == ESpatialStatus::Ready && Result.DefinitionId == 51 && Result.Count == 1 && Result.Rows[0].Point == Points[1]);
	return true;
}
}
#endif
