#include "SSpatialProgramEditor.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Layout/SSeparator.h"

namespace Nexus::Spatial::Editor
{
namespace
{
using EKind = ENexusSpatialProgramStageKind;
using EInput = ENexusSpatialProgramInputKind;

TArray<FChoice> ChoiceList(std::initializer_list<TPair<int64, const TCHAR*>> Entries)
{
	TArray<FChoice> Result;
	for (const auto& Entry : Entries)
	{
		Result.Add({Entry.Key, Text(Entry.Value)});
	}
	return Result;
}

TSharedRef<SWidget> Section(FText Caption, const TSharedRef<SVerticalBox>& Rows)
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Outline"))).Padding(1)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Header(MoveTemp(Caption))]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Panel"))).Padding(FMargin(9, 5))[Rows]]
	];
}

TSharedRef<SWidget> TwoFields(const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 4, 0)[Left]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(4, 0, 0, 0)[Right];
}

class SScoreCurve final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SScoreCurve) {}
		SLATE_ARGUMENT(ENexusSpatialProgramCurve, Curve)
		SLATE_ARGUMENT(bool, Lower)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments)
	{
		Curve = Arguments._Curve;
		bLower = Arguments._Lower;
		SetVisibility(EVisibility::HitTestInvisible);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(210, 64); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const FVector2f Size(Geometry.GetLocalSize());
		const float W = FMath::Max(1.0F, Size.X - 16);
		const float H = FMath::Max(1.0F, Size.Y - 16);
		const FPaintGeometry Paint = Geometry.ToPaintGeometry();
		FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{{8, 8}, {8, H + 8}, {W + 8, H + 8}},
			ESlateDrawEffect::None, FStyle::Color(TEXT("Muted")), true, 1);
		TArray<FVector2f> Points;
		for (int32 Index = 0; Index <= 32; ++Index)
		{
			const float X = Index / 32.0F;
			const float U = bLower ? 1 - X : X;
			const float Y = Curve == ENexusSpatialProgramCurve::Square ? U * U
				: Curve == ENexusSpatialProgramCurve::SmoothStep ? U * U * (3 - 2 * U) : U;
			Points.Add({8 + X * W, 8 + (1 - Y) * H});
		}
		FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, MoveTemp(Points), ESlateDrawEffect::None, FStyle::Color(TEXT("Accent")), true, 2);
		return Layer + 1;
	}

private:
	ENexusSpatialProgramCurve Curve = ENexusSpatialProgramCurve::Linear;
	bool bLower = false;
};
}

TSharedRef<SWidget> SSpatialProgramEditor::InspectorTitle(FText Title, FText Detail)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(STextBlock).Text(MoveTemp(Title)).Font(FStyle::Font(TEXT("ItemTitle"))).AutoWrapText(true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 7)[Hint(MoveTemp(Detail))];
}

TSharedRef<SWidget> SSpatialProgramEditor::InspectorField(FName Key, FText Caption, const TSharedRef<SWidget>& Control, FText Help)
{
	InspectorFields.Add(Key, Control);
	return SNew(SBorder).Padding(FMargin(4, 2))
		.BorderImage_Lambda([this, Key]
		{
			const bool bIssue = Issues.ContainsByPredicate([this, Key](const FProgramIssue& Issue)
			{
				return Issue.Field == Key && ((Selection == ESelection::Stage && Issue.StageId == SelectedId) || (Selection == ESelection::Settings && Issue.StageId == 0));
			});
			return FStyle::Brush(bIssue ? TEXT("ValidationField") : TEXT("Panel"));
		})
		[Field(MoveTemp(Caption), Control, MoveTemp(Help))];
}

template<typename ValueType>
TSharedRef<SWidget> SSpatialProgramEditor::StageNumber(FName Key, FText Caption, ValueType FNexusSpatialProgramStage::*Member, FText Help)
{
	const int64 Id = SelectedId;
	return InspectorField(Key, Caption, Number<ValueType>(
		[this, Id, Member] { const auto* Entry = Stage(Id); return Entry ? Entry->*Member : ValueType{}; },
		[this, Id, Key, Member](ValueType Value)
		{
			const auto* Entry = Stage(Id);
			if (Entry && Entry->*Member != Value)
			{
				EditStage(Key, Id, [Member, Value](auto& StageEntry) { StageEntry.*Member = Value; });
			}
		}, Caption), MoveTemp(Help));
}

TSharedRef<SWidget> SSpatialProgramEditor::StagePicker(FName Key, FText Caption, TArray<FChoice> Entries,
	TFunction<int64(const FNexusSpatialProgramStage&)> Get, TFunction<void(FNexusSpatialProgramStage&, int64)> Set, FText Help)
{
	const int64 Id = SelectedId;
	const auto* Current = Stage(Id);
	const int64 CurrentValue = Current ? Get(*Current) : 0;
	if (!Entries.ContainsByPredicate([CurrentValue](const FChoice& Choice) { return Choice.Value == CurrentValue; }))
	{
		Entries.Insert({CurrentValue, Text(FString::Printf(TEXT("Missing reference %lld"), CurrentValue)), Text(TEXT("Select a compatible value"))}, 0);
	}
	const TSharedRef<SWidget> Picker = Choices(
		[this, Id, Get] { const auto* Entry = Stage(Id); return Entry ? Get(*Entry) : 0; },
		MoveTemp(Entries),
		[this, Id, Key, Get, Set](int64 Value)
		{
			const auto* Entry = Stage(Id);
			if (Entry && Get(*Entry) != Value)
			{
				EditStage(Key, Id, [Set, Value](auto& StageEntry) { Set(StageEntry, Value); });
			}
		});
	return InspectorField(Key, MoveTemp(Caption), Picker, MoveTemp(Help));
}

TArray<FChoice> SSpatialProgramEditor::ContextChoices(EKind Kind, bool bParameter) const
{
	TArray<FChoice> Result;
	if (bParameter || Kind == EKind::MeasureCustom)
	{
		Result.Add({0, Text(TEXT("None"))});
	}
	if (!Asset.IsValid())
	{
		return Result;
	}
	for (const auto& Entry : Asset->Inputs)
	{
		const bool bCompatible = bParameter ? Entry.Kind == EInput::Scalar :
			Kind == EKind::GeneratePointSet ? Entry.Kind == EInput::PointSet :
			PhaseOf(Kind) == EProgramPhase::Generate ? Entry.Kind == EInput::Point :
			Entry.Kind == EInput::Point || Entry.Kind == EInput::PointSet;
		Result.Add({Entry.Id, Text(FString::Printf(TEXT("%s · %s"), *Entry.Label.ToString(), *InputKindName(Entry.Kind).ToString())),
			bCompatible ? FText::GetEmpty() : Text(TEXT("This input type is incompatible."))});
	}
	return Result;
}

TArray<FChoice> SSpatialProgramEditor::MetricChoices() const
{
	TArray<FChoice> Result;
	if (const auto* Current = Branch())
	{
		for (const auto& Entry : Current->Stages)
		{
			if (PhaseOf(Entry.Kind) == EProgramPhase::Measure)
			{
				Result.Add({Entry.MetricSlot, Text(FString::Printf(TEXT("%s · M%d"), *Entry.Label.ToString(), Entry.MetricSlot))});
			}
		}
	}
	return Result;
}

TSharedRef<SWidget> SSpatialProgramEditor::VectorEditor(FVector Value, TFunction<void(FVector)> Set)
{
	const TSharedRef<FVector> Current = MakeShared<FVector>(Value);
	const TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
	const TCHAR* Coordinates[] = {TEXT("X"), TEXT("Y"), TEXT("Z")};
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Box->AddSlot().FillWidth(1).Padding(Axis == 0 ? 0 : 4, 0, 0, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)[Hint(Text(Coordinates[Axis]))]
			+ SVerticalBox::Slot().AutoHeight()
			[
				Number<double>([Current, Axis] { return (*Current)[Axis]; },
					[Current, Axis, Set](double NewValue)
					{
						if ((*Current)[Axis] != NewValue)
						{
							(*Current)[Axis] = NewValue;
							Set(*Current);
						}
					}, Text(Coordinates[Axis]))
			]
		];
	}
	return Box;
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeScoreCurve(const FNexusSpatialProgramStage& Entry)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(3, 5)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Field"))).Padding(3)
			[SNew(SBox).HeightOverride(62)[SNew(SScoreCurve).Curve(Entry.Curve).Lower(Entry.bPreferLowerValues)]]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 0, 4, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[Hint(Text(FString::Printf(TEXT("%.2f"), Entry.Minimum)))]
			+ SHorizontalBox::Slot().AutoWidth()[Hint(Text(FString::Printf(TEXT("%.2f"), Entry.Maximum)))]
		];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeStageInspector(const FNexusSpatialProgramStage& Entry)
{
	const int64 Id = Entry.Id;
	const EKind Kind = Entry.Kind;
	const EProgramPhase Phase = PhaseOf(Kind);
	const TSharedRef<SVerticalBox> Form = SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()
	[
		InspectorTitle(Entry.Label.IsNone() ? StageName(Kind) : FText::FromName(Entry.Label),
			Text(FString::Printf(TEXT("%s · Stage %lld"), *StageName(Kind).ToString(), Id)))
	];
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
	[
		InspectorField(TEXT("Label"), Text(TEXT("Label")),
			Name([this, Id] { const auto* Current = Stage(Id); return Current ? FText::FromName(Current->Label) : FText::GetEmpty(); },
				[this, Id](FText Value)
				{
					const FName NewName(*Value.ToString().TrimStartAndEnd());
					const auto* Current = Stage(Id);
					if (Current && Current->Label != NewName)
					{
						EditStage(TEXT("Label"), Id, [NewName](auto& Changed) { Changed.Label = NewName; });
					}
				}, Text(TEXT("Stage label"))))
	];

	if (Kind == EKind::Score)
	{
		const TSharedRef<SVerticalBox> Scoring = SNew(SVerticalBox);
		Scoring->AddSlot().AutoHeight()
		[
			TwoFields(StageNumber(TEXT("Weight"), Text(TEXT("Weight")), &FNexusSpatialProgramStage::Weight),
				StagePicker(TEXT("Curve"), Text(TEXT("Curve")), ChoiceList({{0, TEXT("Linear")}, {1, TEXT("Square")}, {2, TEXT("SmoothStep")}}),
					[](const auto& S) { return static_cast<int64>(S.Curve); }, [](auto& S, int64 V) { S.Curve = static_cast<ENexusSpatialProgramCurve>(V); }))
		];
		Scoring->AddSlot().AutoHeight()
		[
			InspectorField(TEXT("bPreferLowerValues"), Text(TEXT("Prefer lower values")),
				SNew(SCheckBox).IsChecked(Entry.bPreferLowerValues ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([this, Id](ECheckBoxState State)
				{
					EditStage(TEXT("bPreferLowerValues"), Id, [State](auto& Changed) { Changed.bPreferLowerValues = State == ECheckBoxState::Checked; });
				})[Hint(Text(TEXT("Invert the score curve")))])
		];
		Scoring->AddSlot().AutoHeight()[MakeScoreCurve(Entry)];
		Form->AddSlot().AutoHeight().Padding(0, 0, 0, 9)[Section(Text(TEXT("Scoring")), Scoring)];
	}

	const TSharedRef<SVerticalBox> Fields = SNew(SVerticalBox);
	if (Phase == EProgramPhase::Generate || Phase == EProgramPhase::Measure)
	{
		Fields->AddSlot().AutoHeight()
		[
			StagePicker(TEXT("InputId"), Text(TEXT("Context input")), ContextChoices(Kind, false),
				[](const auto& S) { return S.InputId; }, [](auto& S, int64 V) { S.InputId = V; },
				Text(TEXT("Select a typed input supplied by the query caller.")))
		];
	}
	if (Kind == EKind::GenerateRing || Kind == EKind::GenerateGrid)
	{
		Fields->AddSlot().AutoHeight()[StageNumber(TEXT("Samples"), Kind == EKind::GenerateGrid ? Text(TEXT("Samples per side")) : Text(TEXT("Samples")), &FNexusSpatialProgramStage::Samples)];
		Fields->AddSlot().AutoHeight()[StageNumber(TEXT("Distance"), Kind == EKind::GenerateGrid ? Text(TEXT("Spacing (m)")) : Text(TEXT("Radius (m)")), &FNexusSpatialProgramStage::Distance)];
	}
	if (Kind == EKind::Project)
	{
		Fields->AddSlot().AutoHeight()[StageNumber(TEXT("Distance"), Text(TEXT("Maximum projection distance (m)")), &FNexusSpatialProgramStage::Distance)];
	}
	if (Kind == EKind::Offset)
	{
		Fields->AddSlot().AutoHeight()[InspectorField(TEXT("Offset"), Text(TEXT("Offset (m)")), VectorEditor(Entry.Offset, [this, Id](FVector Value)
		{
			EditStage(TEXT("Offset"), Id, [Value](auto& S) { S.Offset = Value; });
		}))];
	}
	if (Kind == EKind::Deduplicate)
	{
		Fields->AddSlot().AutoHeight().Padding(4, 6)[Hint(Text(TEXT("Remove duplicate candidate positions while preserving the original order.")))];
	}
	if (Phase == EProgramPhase::Measure)
	{
		Fields->AddSlot().AutoHeight()[StageNumber(TEXT("MetricSlot"), Text(TEXT("Metric slot")), &FNexusSpatialProgramStage::MetricSlot,
			Text(TEXT("Filters and scores can reuse this measurement.")))];
		if (Kind == EKind::MeasureDistance || Kind == EKind::MeasurePathDistance || Kind == EKind::MeasureVisibility)
		{
			Fields->AddSlot().AutoHeight()[StagePicker(TEXT("Reduction"), Text(TEXT("Context reduction")),
				ChoiceList({{0, TEXT("Minimum")}, {1, TEXT("Maximum")}, {2, TEXT("Mean")}}),
				[](const auto& S) { return static_cast<int64>(S.Reduction); }, [](auto& S, int64 V) { S.Reduction = static_cast<ENexusSpatialProgramReduction>(V); })];
		}
		if (Kind == EKind::MeasureCustom)
		{
			Fields->AddSlot().AutoHeight()[StageNumber(TEXT("ExtensionId"), Text(TEXT("Extension ID")), &FNexusSpatialProgramStage::ExtensionId)];
			Fields->AddSlot().AutoHeight()[StageNumber(TEXT("ExtensionVersion"), Text(TEXT("Extension version")), &FNexusSpatialProgramStage::ExtensionVersion)];
			Fields->AddSlot().AutoHeight()[StageNumber(TEXT("ExtensionArgument"), Text(TEXT("Extension argument")), &FNexusSpatialProgramStage::ExtensionArgument)];
		}
	}
	if (Kind == EKind::FilterRange || Kind == EKind::Score)
	{
		Fields->AddSlot().AutoHeight()[StagePicker(TEXT("MetricSlot"), Text(TEXT("Measurement")), MetricChoices(),
			[](const auto& S) { return static_cast<int64>(S.MetricSlot); }, [](auto& S, int64 V) { S.MetricSlot = static_cast<int32>(V); })];
		Fields->AddSlot().AutoHeight()
		[TwoFields(StageNumber(TEXT("Minimum"), Text(TEXT("Minimum")), &FNexusSpatialProgramStage::Minimum),
			StageNumber(TEXT("Maximum"), Text(TEXT("Maximum")), &FNexusSpatialProgramStage::Maximum))];
	}
	if (Kind == EKind::FilterRange || Kind == EKind::Score || Kind == EKind::MeasureCustom)
	{
		Fields->AddSlot().AutoHeight()
		[
			StagePicker(TEXT("ParameterInputId"), Text(TEXT("Scalar parameter")), ContextChoices(Kind, true),
				[](const auto& S) { return S.ParameterInputId; }, [](auto& S, int64 V) { S.ParameterInputId = V; },
				Kind == EKind::MeasureCustom ? Text(TEXT("Optional scalar offsets the extension argument.")) : Text(TEXT("Optional scalar offsets the minimum.")))
		];
	}
	if (IsGroup(Kind))
	{
		Fields->AddSlot().AutoHeight()
		[
			StagePicker(TEXT("Kind"), Text(TEXT("Group operation")), ChoiceList({
				{static_cast<int64>(EKind::BeginAll), TEXT("All (AND)")}, {static_cast<int64>(EKind::BeginAny), TEXT("Any (OR)")},
				{static_cast<int64>(EKind::BeginNot), TEXT("Not (NOT)")}}),
				[](const auto& S) { return static_cast<int64>(S.Kind); }, [](auto& S, int64 V) { S.Kind = static_cast<EKind>(V); })
		];
		Fields->AddSlot().AutoHeight().Padding(4, 5)[Hint(Text(Kind == EKind::BeginAll ? TEXT("Every child rule must pass.") :
			Kind == EKind::BeginAny ? TEXT("At least one child rule must pass.") : TEXT("Invert exactly one child rule.")))];
		Fields->AddSlot().AutoHeight().Padding(4, 6)
		[MakeAddMenu(Text(TEXT("+ Add child rule")), FOnGetContent::CreateSP(this, &SSpatialProgramEditor::MakeStageMenu, EProgramPhase::Filter, Id))];
	}
	if (Kind == EKind::EndGroup)
	{
		Fields->AddSlot().AutoHeight()[Hint(Text(TEXT("This closing boundary has no matching group. Delete it and create a valid group.")))];
	}
	Form->AddSlot().AutoHeight()
	[
		Section(Text(Kind == EKind::Score ? TEXT("Input & normalization") : Phase == EProgramPhase::Generate ? TEXT("Generator settings") :
			Phase == EProgramPhase::Measure ? TEXT("Measurement") : Phase == EProgramPhase::Filter ? TEXT("Filter") : TEXT("Transform settings")), Fields)
	];
	return Form;
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeInputInspector(const FNexusSpatialProgramInput& Entry)
{
	const int64 Id = Entry.Id;
	const auto Change = [this, Id](TFunction<void(FNexusSpatialProgramInput&)> Apply)
	{
		Edit(Text(TEXT("Edit query input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs),
			[Id, Apply = MoveTemp(Apply)](UNexusSpatialQueryProgram& Query)
			{
				if (auto* Current = Query.Inputs.FindByPredicate([Id](const auto& Candidate) { return Candidate.Id == Id; }))
				{
					Apply(*Current);
					return true;
				}
				return false;
			});
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[InspectorTitle(FText::FromName(Entry.Label), Text(FString::Printf(TEXT("Context input · ID %lld"), Id)))]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Section(Text(TEXT("Binding")), SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				InspectorField(TEXT("Label"), Text(TEXT("Label")), Name(
					[this, Id] { const auto* Current = Input(Id); return Current ? FText::FromName(Current->Label) : FText::GetEmpty(); },
					[this, Id, Change](FText Value)
					{
						const FName NewName(*Value.ToString().TrimStartAndEnd());
						if (const auto* Current = Input(Id); Current && Current->Label != NewName)
						{
							Change([NewName](auto& Target) { Target.Label = NewName; });
						}
					}, Text(TEXT("Input label"))))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				InspectorField(TEXT("Kind"), Text(TEXT("Value type")), Choices(
					[this, Id] { const auto* Current = Input(Id); return Current ? static_cast<int64>(Current->Kind) : 0; },
					ChoiceList({{0, TEXT("Point")}, {1, TEXT("Point set")}, {2, TEXT("Scalar")}}),
					[Change](int64 Value) { Change([Value](auto& Target) { Target.Kind = static_cast<EInput>(Value); }); }),
					Text(TEXT("Supplied by the caller when a cooked query runs.")))
			])
		];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeTestBinding(int32 TestIndex, const FNexusSpatialProgramTestInput& Binding)
{
	const int64 Id = Binding.InputId;
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const auto Change = [this, TestIndex, Id](TFunction<void(FNexusSpatialProgramTestInput&)> Apply)
	{
		EditTest(TestIndex, [Id, Apply = MoveTemp(Apply)](auto& Test)
		{
			if (auto* Target = Test.Inputs.FindByPredicate([Id](const auto& Entry) { return Entry.InputId == Id; }))
			{
				Apply(*Target);
			}
		});
	};
	if (Binding.Kind == EInput::Scalar)
	{
		Rows->AddSlot().AutoHeight()
		[
			Field(Text(TEXT("Scalar value")), Number<double>([Value = Binding.Scalar] { return Value; },
				[Change, Previous = Binding.Scalar](double Value) { if (Value != Previous) { Change([Value](auto& Target) { Target.Scalar = Value; }); } },
				Text(TEXT("Scalar value"))))
		];
	}
	else if (Binding.Kind == EInput::Point)
	{
		Rows->AddSlot().AutoHeight()[Field(Text(TEXT("Position (m)")), VectorEditor(Binding.Point, [Change](FVector Value)
		{
			Change([Value](auto& Target) { Target.Point = Value; });
		}))];
	}
	else
	{
		for (int32 Index = 0; Index < Binding.Points.Num(); ++Index)
		{
			Rows->AddSlot().AutoHeight().Padding(0, 3)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[VectorEditor(Binding.Points[Index], [Change, Index](FVector Value)
				{
					Change([Index, Value](auto& Target) { if (Target.Points.IsValidIndex(Index)) { Target.Points[Index] = Value; } });
				})]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(4, 0, 0, 0)
				[Button(Text(TEXT("×")), FOnClicked::CreateLambda([Change, Index]
				{
					Change([Index](auto& Target) { if (Target.Points.IsValidIndex(Index)) { Target.Points.RemoveAt(Index); } });
					return FReply::Handled();
				}), false, true)]
			];
		}
		Rows->AddSlot().AutoHeight().Padding(0, 4)
		[
			Button(Text(TEXT("+ Add point")), FOnClicked::CreateLambda([Change]
			{
				Change([](auto& Target) { if (Target.Points.Num() < static_cast<int32>(FSpatialProgramLimits::MaxPointSet)) { Target.Points.Add(FVector::ZeroVector); } });
				return FReply::Handled();
			}))
		];
	}
	return Section(Text(FString::Printf(TEXT("%s · %s"), *InputLabel(Id).ToString(), *InputKindName(Binding.Kind).ToString())), Rows);
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeTestInspector(const FNexusSpatialProgramTestCase& Entry)
{
	const int32 Index = static_cast<int32>(SelectedId);
	const TSharedRef<SVerticalBox> Form = SNew(SVerticalBox);
	const TSharedRef<SVerticalBox> Expectation = SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()[InspectorTitle(FText::FromName(Entry.Label), Text(TEXT("Saved deterministic test case")))];
	Expectation->AddSlot().AutoHeight()
	[
		Field(Text(TEXT("Label")), Name([Name = Entry.Label] { return FText::FromName(Name); },
			[this, Index, Previous = Entry.Label](FText Value)
			{
				const FName NewName(*Value.ToString().TrimStartAndEnd());
				if (NewName != Previous)
				{
					EditTest(Index, [NewName](auto& Target) { Target.Label = NewName; });
				}
			}, Text(TEXT("Test label"))))
	];
	Expectation->AddSlot().AutoHeight()
	[
		Field(Text(TEXT("Expected status")), Choices([Status = Entry.ExpectedStatus] { return static_cast<int64>(Status); },
			ChoiceList({{0, TEXT("Ready")}, {1, TEXT("Empty")}}), [this, Index](int64 Value)
			{
				EditTest(Index, [Value](auto& Target) { Target.ExpectedStatus = static_cast<ENexusSpatialProgramExpectedStatus>(Value); });
			}))
	];
	if (Entry.ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready)
	{
		Expectation->AddSlot().AutoHeight().Padding(4)
		[
			SNew(SCheckBox).IsChecked(Entry.bCheckWinner ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged_Lambda([this, Index](ECheckBoxState State)
			{
				EditTest(Index, [State](auto& Target) { Target.bCheckWinner = State == ECheckBoxState::Checked; });
			})[Label(Text(TEXT("Check winning point")))]
		];
		if (Entry.bCheckWinner)
		{
			Expectation->AddSlot().AutoHeight()[Field(Text(TEXT("Expected winner (m)")), VectorEditor(Entry.ExpectedWinner, [this, Index](FVector Value)
			{
				EditTest(Index, [Value](auto& Target) { Target.ExpectedWinner = Value; });
			}))];
			Expectation->AddSlot().AutoHeight()[Field(Text(TEXT("Tolerance (m)")), Number<double>([Value = Entry.Tolerance] { return Value; },
				[this, Index, Previous = Entry.Tolerance](double Value) { if (Value != Previous) { EditTest(Index, [Value](auto& Target) { Target.Tolerance = Value; }); } },
				Text(TEXT("Tolerance"))))];
		}
	}
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 9)[Section(Text(TEXT("Expectation")), Expectation)];
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 9)
	[
		Section(Text(TEXT("Query origin")), SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Field(Text(TEXT("Origin (m)")), VectorEditor(Entry.Origin, [this, Index](FVector Value)
		{
			EditTest(Index, [Value](auto& Target) { Target.Origin = Value; });
		}))])
	];
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 7)
	[
		Button(Text(TEXT("Synchronize input bindings")), FOnClicked::CreateLambda([this, Index]
		{
			if (const UNexusSpatialQueryProgram* Query = Asset.Get())
			{
				EditTest(Index, [Query](auto& Target) { SyncTestBindings(*Query, Target); });
			}
			return FReply::Handled();
		}))
	];
	for (const FNexusSpatialProgramTestInput& Binding : Entry.Inputs)
	{
		Form->AddSlot().AutoHeight().Padding(0, 0, 0, 7)[MakeTestBinding(Index, Binding)];
	}
	if (const FTestReport* Report = TestReports.Find(Index))
	{
		Form->AddSlot().AutoHeight().Padding(0, 5)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(Report->bPassed ? TEXT("SuccessPanel") : TEXT("ValidationPanel"))).Padding(9)
			[SNew(STextBlock).Text(Text(Report->Detail)).AutoWrapText(true).ColorAndOpacity(FStyle::Color(Report->bPassed ? TEXT("Success") : TEXT("Error")))]
		];
	}
	Form->AddSlot().AutoHeight().Padding(0, 7)[Hint(Text(TEXT("Navigation and physics-dependent tests require a deterministic provider in C++ automation.")))];
	return Form;
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeSettingsInspector()
{
	const TSharedRef<SVerticalBox> Form = SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()[InspectorTitle(Text(TEXT("Query settings")), Text(TEXT("Cooked definition & hard limits")))];
	const auto Setting = [this]<typename NumberType>(FName Property, FText Caption, NumberType UNexusSpatialQueryProgram::*Member)
	{
		return InspectorField(Property, Caption, Number<NumberType>([this, Member] { return Asset.IsValid() ? Asset.Get()->*Member : NumberType{}; },
			[this, Property, Member](NumberType Value)
			{
				if (Asset.IsValid() && Asset.Get()->*Member != Value)
				{
					Edit(Text(TEXT("Edit program settings")), Property, [Member, Value](auto& Query) { Query.*Member = Value; return true; });
				}
			}, Caption));
	};
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 9)
	[
		Section(Text(TEXT("Identity")), SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("QueryId"), Text(TEXT("Query ID")), &UNexusSpatialQueryProgram::QueryId)]
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("Revision"), Text(TEXT("Revision")), &UNexusSpatialQueryProgram::Revision)])
	];
	Form->AddSlot().AutoHeight().Padding(0, 0, 0, 9)
	[
		Section(Text(TEXT("Execution budgets")), SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("CandidateLimit"), Text(TEXT("Candidate limit")), &UNexusSpatialQueryProgram::CandidateLimit)]
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("ResultLimit"), Text(TEXT("Result limit")), &UNexusSpatialQueryProgram::ResultLimit)]
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("RayLimit"), Text(TEXT("Ray limit")), &UNexusSpatialQueryProgram::RayLimit)]
			+ SVerticalBox::Slot().AutoHeight()[Setting(TEXT("SearchNodeLimit"), Text(TEXT("Search node limit")), &UNexusSpatialQueryProgram::SearchNodeLimit)])
	];
	if (const FNexusSpatialProgramBranch* Current = Branch())
	{
		const int32 Index = BranchIndex;
		Form->AddSlot().AutoHeight()
		[
			Section(Text(TEXT("Selected branch")), SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Field(Text(TEXT("Branch label")), Name([this] { return Branch() ? FText::FromName(Branch()->Label) : FText::GetEmpty(); },
				[this, Index](FText Value)
				{
					const FName NewName(*Value.ToString().TrimStartAndEnd());
					if (Branch() && Index == BranchIndex && Branch()->Label != NewName)
					{
						Edit(Text(TEXT("Rename branch")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [Index, NewName](auto& Query)
						{
							if (!Query.Branches.IsValidIndex(Index))
							{
								return false;
							}
							Query.Branches[Index].Label = NewName;
							return true;
						});
					}
				}, Text(TEXT("Branch label"))), Text(TEXT("Branches run in order; an empty branch triggers the next.")))]
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				TwoFields(Button(Text(TEXT("Move earlier")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::MoveBranch, -1)),
					Button(Text(TEXT("Move later")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::MoveBranch, 1)))
			])
		];
	}
	return Form;
}

void SSpatialProgramEditor::RebuildInspector()
{
	InspectorFields.Reset();
	TSharedRef<SWidget> Content = SNullWidget::NullWidget;
	TSharedRef<SWidget> Footer = SNullWidget::NullWidget;
	switch (Selection)
	{
	case ESelection::Stage:
		if (const auto* Selected = Stage(SelectedId))
		{
			Content = MakeStageInspector(*Selected);
			Footer = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Delete Stage")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true)]
				+ SHorizontalBox::Slot().FillWidth(1)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[Button(Text(TEXT("↑")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::MoveSelected, -1))]
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("↓")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::MoveSelected, 1))];
		}
		break;
	case ESelection::Input:
		if (const auto* Selected = Input(SelectedId))
		{
			Content = MakeInputInspector(*Selected);
			Footer = Button(Text(TEXT("Delete Input")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true);
		}
		break;
	case ESelection::Test:
		if (Asset.IsValid() && Asset->TestCases.IsValidIndex(static_cast<int32>(SelectedId)))
		{
			Content = MakeTestInspector(Asset->TestCases[static_cast<int32>(SelectedId)]);
			Footer = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Delete Test")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true)]
				+ SHorizontalBox::Slot().FillWidth(1)
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Run Test")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::RunTests, true))];
		}
		break;
	case ESelection::Settings:
		Content = MakeSettingsInspector();
		if (Branch())
		{
			Footer = Button(Text(TEXT("Delete Branch")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true);
		}
		break;
	}
	InspectorContent->SetContent(Content);
	InspectorFooter->SetContent(Footer);
}
}
