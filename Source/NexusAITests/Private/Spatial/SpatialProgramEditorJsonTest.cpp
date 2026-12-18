#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Editor.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Spatial/SpatialProgramEditorJson.h"
#include "UObject/Class.h"
#include <algorithm>

namespace Nexus::Spatial::Tests::ProgramJson
{
namespace
{
using Editor::FSpatialProgramEditorJson;
using EKind = ENexusSpatialProgramStageKind;
using EInputKind = ENexusSpatialProgramInputKind;
using ENodeKind = ENexusSpatialGraphNodeKind;

FNexusSpatialProgramStage& AddStage(FNexusSpatialProgramBranch& Branch, int64 Id, EKind Kind,
	int64 InputId = 0, int32 MetricSlot = 0)
{
	FNexusSpatialProgramStage& Stage = Branch.Stages.AddDefaulted_GetRef();
	Stage.Id = Id;
	Stage.Kind = Kind;
	Stage.InputId = InputId;
	Stage.MetricSlot = MetricSlot;
	return Stage;
}

UNexusSpatialQueryProgram* MakeLegacyJsonProgram(int64 QueryId)
{
	UNexusSpatialQueryProgram* Program = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Program->QueryId = QueryId;
	Program->Revision = 9007199254741001LL;
	Program->CandidateLimit = 25;
	Program->ResultLimit = 1;
	Program->RayLimit = 31;
	Program->SearchNodeLimit = 777;
	Program->Inputs = {
		{91, TEXT("Lookouts"), EInputKind::PointSet},
		{92, TEXT("Ground"), EInputKind::Point},
		{93, TEXT("Threshold"), EInputKind::Scalar}
	};
	FNexusSpatialProgramBranch& Primary = Program->Branches.AddDefaulted_GetRef();
	Primary.Label = TEXT("Primary");
	AddStage(Primary, 11, EKind::GeneratePointSet, 91).Label = TEXT("Generate lookouts");
	AddStage(Primary, 12, EKind::MeasureHeight, 92, 7);
	AddStage(Primary, 13, EKind::BeginAll);
	FNexusSpatialProgramStage& FirstPredicate = AddStage(Primary, 14, EKind::FilterRange, 0, 7);
	FirstPredicate.Minimum = 100.0;
	FirstPredicate.Maximum = 200.0;
	FirstPredicate.ParameterInputId = 93;
	AddStage(Primary, 15, EKind::FilterRange, 0, 7).Maximum = 50.0;
	AddStage(Primary, 16, EKind::EndGroup);
	AddStage(Primary, 17, EKind::Score, 0, 7).Maximum = 10.0;

	FNexusSpatialProgramBranch& Fallback = Program->Branches.AddDefaulted_GetRef();
	Fallback.Label = TEXT("Fallback");
	AddStage(Fallback, 31, EKind::GeneratePointSet, 91);
	AddStage(Fallback, 32, EKind::MeasureHeight, 92, 11);
	FNexusSpatialProgramStage& Score = AddStage(Fallback, 33, EKind::Score, 0, 11);
	Score.Maximum = 10.0;
	Score.Weight = 2.5;
	Score.Curve = ENexusSpatialProgramCurve::SmoothStep;

	FNexusSpatialProgramTestCase& Fixture = Program->TestCases.AddDefaulted_GetRef();
	Fixture.Label = TEXT("Fallback selects highest point");
	Fixture.Origin = FVector(1.0, 2.0, 0.0);
	FNexusSpatialProgramTestInput& Points = Fixture.Inputs.AddDefaulted_GetRef();
	Points.InputId = 91;
	Points.Kind = EInputKind::PointSet;
	Points.Points = {FVector(3.0, 0.0, 3.0), FVector(6.0, 0.0, 7.0)};
	Fixture.ExpectedWinner = Points.Points.Last();
	Fixture.bCheckWinner = true;
	Fixture.Tolerance = 0.125;
	Fixture.Inputs.AddDefaulted_GetRef().InputId = 92;
	FNexusSpatialProgramTestInput& Scalar = Fixture.Inputs.AddDefaulted_GetRef();
	Scalar.InputId = 93;
	Scalar.Kind = EInputKind::Scalar;
	Scalar.Scalar = 1.0;
	return Program;
}

bool MakeGraph(UNexusSpatialQueryProgram& Program)
{
	FText Error;
	if (!Program.EnsureAuthoringGraph(Error))
	{
		return false;
	}
	FNexusSpatialGraphNode& Comment = Program.AuthoringGraph.Nodes.AddDefaulted_GetRef();
	Comment.Id = FGuid::NewGuid();
	Comment.Kind = ENodeKind::Comment;
	Comment.Label = TEXT("Authored comment with \"quotes\"");
	Comment.Position = FIntPoint(-131, 452);
	Comment.Size = FIntPoint(397, 263);
	return Program.RecookAuthoring().Status == ESpatialStatus::Ready;
}

template <typename ElementType>
bool EqualStructArray(const TArray<ElementType>& First, const TArray<ElementType>& Second)
{
	if (First.Num() != Second.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < First.Num(); ++Index)
	{
		if (!ElementType::StaticStruct()->CompareScriptStruct(&First[Index], &Second[Index], 0))
		{
			return false;
		}
	}
	return true;
}

bool EqualAuthoring(const UNexusSpatialQueryProgram& First, const UNexusSpatialQueryProgram& Second)
{
	return First.QueryId == Second.QueryId && First.Revision == Second.Revision &&
		First.CandidateLimit == Second.CandidateLimit && First.ResultLimit == Second.ResultLimit &&
		First.RayLimit == Second.RayLimit && First.SearchNodeLimit == Second.SearchNodeLimit &&
		EqualStructArray(First.Inputs, Second.Inputs) && EqualStructArray(First.Branches, Second.Branches) &&
		FNexusSpatialQueryGraph::StaticStruct()->CompareScriptStruct(&First.AuthoringGraph, &Second.AuthoringGraph, 0) &&
		EqualStructArray(First.TestCases, Second.TestCases);
}

bool EqualBytes(const FSpatialProgramLease& First, const FSpatialProgramLease& Second)
{
	return First && Second && std::ranges::equal(First->GetBytes(), Second->GetBytes());
}

// Only replaces simple top-level document values used by the malformed-input tests.
FString ReplaceRootValue(const FString& Json, const TCHAR* Key, const TCHAR* Value)
{
	const FString Field = FString::Printf(TEXT("\"%s\""), Key);
	const int32 FieldIndex = Json.Find(Field, ESearchCase::CaseSensitive);
	if (FieldIndex == INDEX_NONE)
	{
		return {};
	}
	const int32 Colon = Json.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, FieldIndex + Field.Len());
	if (Colon == INDEX_NONE)
	{
		return {};
	}
	int32 Start = Colon + 1;
	while (Start < Json.Len() && FChar::IsWhitespace(Json[Start]))
	{
		++Start;
	}
	int32 End = Start;
	if (Start < Json.Len() && Json[Start] == TEXT('"'))
	{
		++End;
		while (End < Json.Len() && Json[End] != TEXT('"'))
		{
			++End;
		}
		++End;
	}
	else
	{
		while (End < Json.Len() && Json[End] != TEXT(',') && Json[End] != TEXT('}') && !FChar::IsWhitespace(Json[End]))
		{
			++End;
		}
	}
	return Json.Left(Start) + Value + Json.Mid(End);
}

// Removes a simple string field from our exported test document to recreate the v1 graph schema.
FString RemoveStringField(FString Json, const TCHAR* Key)
{
	const FString Field = FString::Printf(TEXT("\"%s\""), Key);
	for (;;)
	{
		int32 Start = Json.Find(Field, ESearchCase::CaseSensitive);
		if (Start == INDEX_NONE)
		{
			return Json;
		}
		const int32 Colon = Json.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Field.Len());
		const int32 OpenQuote = Json.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Colon + 1);
		const int32 CloseQuote = Json.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, OpenQuote + 1);
		if (Colon == INDEX_NONE || OpenQuote == INDEX_NONE || CloseQuote == INDEX_NONE)
		{
			return {};
		}
		int32 End = CloseQuote + 1;
		while (End < Json.Len() && FChar::IsWhitespace(Json[End]))
		{
			++End;
		}
		if (End < Json.Len() && Json[End] == TEXT(','))
		{
			++End;
		}
		else
		{
			while (Start > 0 && FChar::IsWhitespace(Json[Start - 1]))
			{
				--Start;
			}
			if (Start > 0 && Json[Start - 1] == TEXT(','))
			{
				--Start;
			}
			else
			{
				return {};
			}
		}
		Json = Json.Left(Start) + Json.Mid(End);
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramEditorJsonRoundTripTest, "NexusAI.Spatial.Editor.ProgramJson.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramEditorJsonRoundTripTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram& Source = *MakeLegacyJsonProgram(9007199254740993LL);
	if (!TestTrue(TEXT("Source graph is valid and cooks"), MakeGraph(Source)))
	{
		return false;
	}
	const FSpatialProgramLease Original = Source.AcquireRevision();
	FNexusSpatialGraphNode* Measurement = Source.AuthoringGraph.Nodes.FindByPredicate([](const auto& Node)
	{
		return Node.Kind == ENodeKind::Stage && Node.Stage.Id == 12;
	});
	if (!TestNotNull(TEXT("Source measurement exists"), Measurement))
	{
		return false;
	}
	Measurement->OutputName = TEXT("HeightAboveGround");
	FString Json;
	const FText WriteError = FSpatialProgramEditorJson::Encode(Source, Json);
	if (!TestTrue(TEXT("Export succeeds"), WriteError.IsEmpty()))
	{
		AddError(WriteError.ToString());
		return false;
	}
	const FSpatialProgramEditorJson Review = FSpatialProgramEditorJson::Decode(Json);
	const UNexusSpatialQueryProgram* Candidate = Review.GetCandidate();
	if (!TestNotNull(TEXT("Current JSON produces a validated candidate"), Candidate))
	{
		AddError(Review.GetErrorPath() + TEXT(" ") + Review.GetError().ToString());
		return false;
	}
	TestEqual(TEXT("Schema version"), Review.GetSourceVersion(), FSpatialProgramEditorJson::CurrentVersion);
	TestTrue(TEXT("Current JSON has no validation error"), Review.GetError().IsEmpty());
	TestTrue(TEXT("Exact authored settings, IDs, links, comments, positions and fixtures survive JSON"), EqualAuthoring(Source, *Candidate));
	FSpatialProgramLease CandidateCook;
	TestTrue(TEXT("Candidate cooks byte-for-byte identically, including IDs above the exact JSON number range"),
		Candidate->CookAuthoring(CandidateCook).Status == ESpatialStatus::Ready && EqualBytes(Original, CandidateCook));
	FString Report;
	TestTrue(TEXT("Imported fixture still executes successfully"), Candidate->RunTestCase(0, Report));
	TestTrue(TEXT("Fixture presence is visible during review"), !Review.GetWarnings().IsEmpty());

	UNexusSpatialQueryProgram& Target = *MakeLegacyJsonProgram(72);
	if (!TestTrue(TEXT("Target query cooks before import"), MakeGraph(Target)))
	{
		return false;
	}
	const FSpatialProgramLease PreviousTarget = Target.AcquireRevision();
	const int64 PreviousQueryId = Target.QueryId;
	FString Before;
	if (!TestTrue(TEXT("Existing target authoring can be captured"), FSpatialProgramEditorJson::Encode(Target, Before).IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("Decode has not changed the existing target revision"), Target.AcquireRevision().get() == PreviousTarget.get());
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		TestFalse(TEXT("Applying a validated review can fail safely when runtime publication cannot allocate"), Review.ApplyTo(Target));
	}
	FString AfterFault;
	TestTrue(TEXT("Failed runtime publication leaves authoring and the active revision unchanged"),
		FSpatialProgramEditorJson::Encode(Target, AfterFault).IsEmpty() && AfterFault == Before &&
		Target.AcquireRevision().get() == PreviousTarget.get());
	if (!TestTrue(TEXT("Confirmation applies the validated candidate"), Review.ApplyTo(Target)))
	{
		return false;
	}
	TestTrue(TEXT("Confirmation replaces all authored fields"), EqualAuthoring(Source, Target));
	TestTrue(TEXT("Confirmation publishes the validated cooked query"), EqualBytes(Original, Target.AcquireRevision()));
	TestTrue(TEXT("Holding the previous target lease remains safe"), PreviousTarget && PreviousQueryId != Target.QueryId &&
		!EqualBytes(PreviousTarget, Target.AcquireRevision()));
	if (!TestTrue(TEXT("Import can be undone as a single transaction"), GEditor && GEditor->UndoTransaction()))
	{
		return false;
	}
	FString Undone;
	TestTrue(TEXT("Undo restores authored fields and cooked revision"),
		FSpatialProgramEditorJson::Encode(Target, Undone).IsEmpty() && Undone == Before &&
		EqualBytes(PreviousTarget, Target.AcquireRevision()));
	TestTrue(TEXT("Redo restores imported authoring and cooked bytes"),
		GEditor->RedoTransaction() && EqualAuthoring(Source, Target) && EqualBytes(Original, Target.AcquireRevision()));
	TestTrue(TEXT("Source lease remains unchanged through import"), Source.AcquireRevision().get() == Original.get());
	FString OriginalJson;
	TestTrue(TEXT("Source authoring remains unchanged through export, decode and apply"),
		FSpatialProgramEditorJson::Encode(Source, OriginalJson).IsEmpty() && Json == OriginalJson);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramEditorJsonValidationTest, "NexusAI.Spatial.Editor.ProgramJson.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramEditorJsonValidationTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram& Target = *MakeLegacyJsonProgram(73);
	UNexusSpatialQueryProgram& Source = *MakeLegacyJsonProgram(74);
	if (!TestTrue(TEXT("Source and destination graphs cook"), MakeGraph(Source) && MakeGraph(Target)))
	{
		return false;
	}
	const FSpatialProgramLease PreviousTarget = Target.AcquireRevision();
	const FSpatialProgramLease PreviousSource = Source.AcquireRevision();
	FString Before;
	FString Json;
	if (!TestTrue(TEXT("Baseline documents export"), FSpatialProgramEditorJson::Encode(Target, Before).IsEmpty() &&
		FSpatialProgramEditorJson::Encode(Source, Json).IsEmpty()))
	{
		return false;
	}
	const auto Reject = [&](const FString& Document, const TCHAR* Case, const TCHAR* ExpectedPath = nullptr)
	{
		const FSpatialProgramEditorJson Review = FSpatialProgramEditorJson::Decode(Document);
		TestNull(FString::Printf(TEXT("%s cannot produce a validated candidate"), Case), Review.GetCandidate());
		TestFalse(FString::Printf(TEXT("%s reports the import error"), Case), Review.GetError().IsEmpty());
		if (ExpectedPath)
		{
			TestEqual(FString::Printf(TEXT("%s identifies the offending field"), Case), Review.GetErrorPath(), FString(ExpectedPath));
		}
		TestFalse(FString::Printf(TEXT("%s cannot be applied"), Case), Review.ApplyTo(Target));
		FString After;
		TestTrue(FString::Printf(TEXT("%s preserves every authored field and the active revision"), Case),
			FSpatialProgramEditorJson::Encode(Target, After).IsEmpty() && After == Before &&
			Target.AcquireRevision().get() == PreviousTarget.get());
	};

	Reject(TEXT("{"), TEXT("Malformed JSON"));
	Reject(TEXT("[]"), TEXT("Non-object JSON document"));
	Reject(Json.Replace(TEXT("\"candidateLimit\""), TEXT("\"unknownBudget\"")), TEXT("Missing required field"), TEXT("$.candidateLimit"));
	Reject(RemoveStringField(Json, TEXT("outputName")), TEXT("Version two graph is missing required output name metadata"));
	Reject(ReplaceRootValue(Json, TEXT("scalarMode"), TEXT("\"UnsupportedMode\"")), TEXT("Unknown scalar binding mode"));
	Reject(ReplaceRootValue(Json, TEXT("format"), TEXT("\"UnrelatedFormat\"")), TEXT("Wrong document format"), TEXT("$.format"));
	const FString FutureVersion = FString::FromInt(FSpatialProgramEditorJson::CurrentVersion + 1);
	Reject(ReplaceRootValue(Json, TEXT("schemaVersion"), *FutureVersion), TEXT("Future schema"), TEXT("$.schemaVersion"));
	Reject(ReplaceRootValue(Json, TEXT("schemaVersion"), TEXT("0")), TEXT("Unsupported older schema"), TEXT("$.schemaVersion"));
	Reject(ReplaceRootValue(Json, TEXT("queryId"), TEXT("74.5")), TEXT("Fractional numeric ID"), TEXT("$.queryId"));
	Reject(ReplaceRootValue(Json, TEXT("queryId"), TEXT("9007199254740993")), TEXT("Imprecise numeric ID"), TEXT("$.queryId"));
	Reject(ReplaceRootValue(Json, TEXT("candidateLimit"), TEXT("999999")), TEXT("Unbounded candidate budget"));

	UNexusSpatialQueryProgram& Invalid = *DuplicateObject(&Source, GetTransientPackage());
	const FNexusSpatialGraphNode DuplicateNode = Invalid.AuthoringGraph.Nodes[0];
	Invalid.AuthoringGraph.Nodes.Add(DuplicateNode);
	FString InvalidDoc;
	if (TestTrue(TEXT("An invalid authored graph can still be exported"), FSpatialProgramEditorJson::Encode(Invalid, InvalidDoc).IsEmpty()))
	{
		Reject(InvalidDoc, TEXT("Duplicate graph node ID"));
	}

	Invalid.AuthoringGraph = Source.AuthoringGraph;
	Invalid.TestCases[0].Inputs[0].InputId = 87654;
	if (TestTrue(TEXT("An authored fixture with a bad reference can still be exported"), FSpatialProgramEditorJson::Encode(Invalid, InvalidDoc).IsEmpty()))
	{
		Reject(InvalidDoc, TEXT("Invalid test fixture input"), TEXT("$.testCases[0].inputs[0]"));
	}
	TestTrue(TEXT("Source revision stays published unchanged"), Source.AcquireRevision().get() == PreviousSource.get());
	FString AfterSource;
	TestTrue(TEXT("Rejecting documents never mutates the source"),
		FSpatialProgramEditorJson::Encode(Source, AfterSource).IsEmpty() && AfterSource == Json);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramEditorJsonMigrationTest, "NexusAI.Spatial.Editor.ProgramJson.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramEditorJsonMigrationTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram& Legacy = *MakeLegacyJsonProgram(75);
	if (!TestTrue(TEXT("Legacy query cooks"), Legacy.RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialProgramLease Original = Legacy.AcquireRevision();
	FString LegacyJson;
	if (!TestTrue(TEXT("Legacy stage-array document exports"), FSpatialProgramEditorJson::Encode(Legacy, LegacyJson).IsEmpty()))
	{
		return false;
	}
	const FSpatialProgramEditorJson LegacyReview = FSpatialProgramEditorJson::Decode(LegacyJson);
	const UNexusSpatialQueryProgram* Candidate = LegacyReview.GetCandidate();
	if (!TestNotNull(TEXT("Legacy authoring is converted to a validated candidate"), Candidate))
	{
		AddError(LegacyReview.GetErrorPath() + TEXT(" ") + LegacyReview.GetError().ToString());
		return false;
	}
	TestTrue(TEXT("Legacy authoring migration and fixture warning are visible during review"), LegacyReview.GetWarnings().Num() >= 2 &&
		Candidate->Branches.IsEmpty() && Candidate->AuthoringGraph.Version == FNexusSpatialQueryGraph::CurrentVersion);
	FSpatialProgramLease CandidateCook;
	TestTrue(TEXT("Migrating from stage arrays preserves cooked bytes"),
		Candidate->CookAuthoring(CandidateCook).Status == ESpatialStatus::Ready && EqualBytes(Original, CandidateCook));
	TestTrue(TEXT("Review never mutates original legacy authoring"), Legacy.AuthoringGraph.Version == 0 &&
		!Legacy.Branches.IsEmpty() && Legacy.AcquireRevision().get() == Original.get());

	if (!TestTrue(TEXT("Legacy source becomes a graph"), MakeGraph(Legacy)))
	{
		return false;
	}
	FString ModernJson;
	if (!TestTrue(TEXT("Version two graph document exports"), FSpatialProgramEditorJson::Encode(Legacy, ModernJson).IsEmpty()))
	{
		return false;
	}
	const FString OldGraphJson = ReplaceRootValue(RemoveStringField(RemoveStringField(ModernJson, TEXT("outputName")), TEXT("scalarMode")),
		TEXT("schemaVersion"), TEXT("1"));
	const FSpatialProgramEditorJson OldGraphReview = FSpatialProgramEditorJson::Decode(OldGraphJson);
	const UNexusSpatialQueryProgram* OldGraphCandidate = OldGraphReview.GetCandidate();
	if (!TestNotNull(TEXT("Version one document with missing named metadata migrates"), OldGraphCandidate))
	{
		AddError(OldGraphReview.GetErrorPath() + TEXT(" ") + OldGraphReview.GetError().ToString());
		return false;
	}
	TestEqual(TEXT("Review identifies the original schema"), OldGraphReview.GetSourceVersion(), 1);
	TestTrue(TEXT("Migration warns about old schema and reproduces deterministic names and modes"),
		OldGraphReview.GetWarnings().Num() >= 2 && EqualAuthoring(Legacy, *OldGraphCandidate));
	FSpatialProgramLease OldGraphCook;
	TestTrue(TEXT("Version one graph migration preserves portable payload"),
		OldGraphCandidate->CookAuthoring(OldGraphCook).Status == ESpatialStatus::Ready && EqualBytes(Original, OldGraphCook));
	Legacy.AuthoringGraph.LayoutVersion = 0;
	const FNexusSpatialGraphNode* OldComment = Legacy.AuthoringGraph.Nodes.FindByPredicate([](const FNexusSpatialGraphNode& Node)
	{
		return Node.Kind == ENodeKind::Comment;
	});
	if (!TestNotNull(TEXT("Comment node exists"), OldComment))
	{
		return false;
	}
	const FGuid OldCommentId = OldComment->Id;
	const FIntPoint OldCommentPosition = OldComment->Position;
	FString OldLayoutJson;
	if (!TestTrue(TEXT("Old layout document exports"), FSpatialProgramEditorJson::Encode(Legacy, OldLayoutJson).IsEmpty()))
	{
		return false;
	}
	const FSpatialProgramEditorJson LayoutReview = FSpatialProgramEditorJson::Decode(OldLayoutJson);
	const UNexusSpatialQueryProgram* LayoutCandidate = LayoutReview.GetCandidate();
	if (!TestNotNull(TEXT("Old layout is supported"), LayoutCandidate))
	{
		return false;
	}
	const FNexusSpatialGraphNode* MigratedComment = LayoutCandidate->AuthoringGraph.Nodes.FindByPredicate([OldCommentId](const FNexusSpatialGraphNode& Node)
	{
		return Node.Id == OldCommentId;
	});
	TestTrue(TEXT("Old layout is upgraded with a separate review warning"), LayoutReview.GetWarnings().Num() >= 2 &&
		LayoutCandidate->AuthoringGraph.LayoutVersion == FNexusSpatialQueryGraph::CurrentLayoutVersion);
	TestTrue(TEXT("Old layout upgrade retains comment identity and placement"), MigratedComment &&
		MigratedComment->Position == OldCommentPosition);
	TestTrue(TEXT("Layout review does not modify the source graph"), Legacy.AuthoringGraph.LayoutVersion == 0 &&
		OldComment->Position == OldCommentPosition);
	FSpatialProgramLease LayoutCook;
	TestTrue(TEXT("Layout migration leaves cooked bytes identical"),
		LayoutCandidate->CookAuthoring(LayoutCook).Status == ESpatialStatus::Ready && EqualBytes(Original, LayoutCook));
	return true;
}
}
#endif
