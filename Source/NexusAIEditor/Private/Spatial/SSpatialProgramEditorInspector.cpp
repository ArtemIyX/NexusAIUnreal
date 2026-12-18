#include "SSpatialProgramEditor.h"
#include "SSpatialNativeGraph.h"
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
			const bool bIssue = Issues.ContainsByPredicate([this, Key](const FSpatialGraphIssue& Issue)
			{
				return Issue.Field == Key && ((Issue.NodeId.IsValid() && Issue.NodeId == SelectedGraphId) || (!Issue.NodeId.IsValid() && Selection == ESelection::Settings));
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

FText SSpatialProgramEditor::InputLabel(int64 Id) const
{
	const auto* Entry = Input(Id);
	return Entry ? FText::FromName(Entry->Label) : Text(FString::Printf(TEXT("Missing input %lld"), Id));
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

TSharedRef<SWidget> SSpatialProgramEditor::MakeConsumers(const TArray<FGuid>& Consumers)
{
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	for (const FGuid Consumer : Consumers)
	{
		Rows->AddSlot().AutoHeight().Padding(0, 2)
		[
			MakeRow(NodeLabel(Consumer), BranchLabel(Asset.IsValid() ? FindSpatialGraphBranch(Asset->AuthoringGraph, Consumer) : FGuid()),
				TAttribute<bool>(false), FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectGraphNode, Consumer))
		];
	}
	if (Consumers.IsEmpty())
	{
		Rows->AddSlot().AutoHeight()[Hint(Text(TEXT("No consumers yet.")))];
	}
	return Section(Text(FString::Printf(TEXT("Used by (%d)"), Consumers.Num())), Rows);
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeInputBinding(ENexusSpatialGraphPin Pin, FName Key, FText Caption, FText Help)
{
	const FGuid TargetId = SelectedGraphId;
	TArray<FChoice> Entries{{0, Text(TEXT("Unbound"))}};
	const int64 Current = Asset.IsValid() ? GetInputBinding(*Asset.Get(), TargetId, Pin) : 0;
	if (Asset.IsValid())
	{
		for (const int64 InputId : GetCompatibleInputIds(*Asset.Get(), TargetId, Pin))
		{
			const auto* Definition = Input(InputId);
			if (Definition)
			{
				Entries.Add({InputId, FText::FromName(Definition->Label), {}, InputKindName(Definition->Kind)});
			}
		}
	}
	if (Entries.Num() == 1)
	{
		Help = Text(TEXT("No compatible inputs. Add one using + in Query inputs, then select it here."));
	}
	if (Current != 0 && !Entries.ContainsByPredicate([Current](const FChoice& Item) { return Item.Value == Current; }))
	{
		Entries.Insert({Current, InputLabel(Current), Text(TEXT("Incompatible or missing"))}, 0);
	}
	return InspectorField(Key, Caption, Choices([this, TargetId, Pin]
		{
			return Asset.IsValid() ? GetInputBinding(*Asset.Get(), TargetId, Pin) : 0;
		}, MoveTemp(Entries), [this, TargetId, Pin](int64 InputId)
		{
			if (Asset.IsValid() && GetInputBinding(*Asset.Get(), TargetId, Pin) != InputId)
			{
				Edit(Text(TEXT("Bind query input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
					[this, TargetId, Pin, InputId](UNexusSpatialQueryProgram& Query)
					{
						return TrySetInputBinding(Query, TargetId, Pin, InputId, ActionNotice);
					});
			}
		}), MoveTemp(Help));
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeMeasurementBinding()
{
	const FGuid TargetId = SelectedGraphId;
	TArray<FGuid> ProducerIds{FGuid()};
	TArray<FChoice> Entries{{0, Text(TEXT("Unbound"))}};
	const FGuid Current = Asset.IsValid() ? GetMeasurementBinding(*Asset.Get(), TargetId) : FGuid();
	if (Asset.IsValid())
	{
		for (const FGuid ProducerId : GetCompatibleMeasurementIds(*Asset.Get(), TargetId))
		{
			if (const FNexusSpatialGraphNode* Producer = GraphNode(ProducerId))
			{
				const int32 Index = ProducerIds.Add(ProducerId);
				Entries.Add({Index, FText::FromName(Producer->OutputName), {}, NodeLabel(ProducerId)});
			}
		}
	}
	if (Current.IsValid() && !ProducerIds.Contains(Current))
	{
		const int32 Index = ProducerIds.Add(Current);
		Entries.Add({Index, Text(TEXT("Unavailable measurement")), Text(TEXT("Choose an earlier measurement in this branch"))});
	}
	return InspectorField(TEXT("MetricSlot"), Text(TEXT("Measurement variable")), Choices(
		[this, TargetId, ProducerIds]
		{
			return static_cast<int64>(Asset.IsValid() ? ProducerIds.IndexOfByKey(GetMeasurementBinding(*Asset.Get(), TargetId)) : 0);
		}, MoveTemp(Entries), [this, TargetId, ProducerIds](int64 Index)
		{
			if (ProducerIds.IsValidIndex(static_cast<int32>(Index)) && Asset.IsValid() &&
				GetMeasurementBinding(*Asset.Get(), TargetId) != ProducerIds[Index])
			{
				const FGuid Producer = ProducerIds[Index];
				Edit(Text(TEXT("Bind measurement variable")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
					[this, TargetId, Producer](UNexusSpatialQueryProgram& Query)
					{
						return TrySetMeasurementBinding(Query, TargetId, Producer, ActionNotice);
					});
			}
		}), Text(TEXT("Choose a variable produced earlier in this branch.")));
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeScalarBinding(const FNexusSpatialProgramStage& Entry)
{
	using EMode = ENexusSpatialScalarBindingMode;
	const FGuid TargetId = SelectedGraphId;
	const EMode Mode = Asset.IsValid() ? GetScalarBindingMode(*Asset.Get(), TargetId) : EMode::Constant;
	const bool bExtension = Entry.Kind == EKind::MeasureCustom;
	const FName Key = bExtension ? TEXT("ExtensionArgument") : TEXT("Minimum");
	const FText Parameter = Text(bExtension ? TEXT("Extension argument") : TEXT("Minimum"));
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const TSharedRef<SHorizontalBox> Modes = SNew(SHorizontalBox);
	for (const EMode Choice : {EMode::Constant, EMode::Input, EMode::ConstantPlusInput})
	{
		const FText Caption = Text(Choice == EMode::Constant ? TEXT("Constant") : Choice == EMode::Input ? TEXT("Input") : TEXT("Constant + input"));
		Modes->AddSlot().FillWidth(1).Padding(1)
		[
			SNew(SButton).ButtonStyle(Choice == Mode ? FStyle::PrimaryButton() : FStyle::Button())
			.HAlign(HAlign_Center).ContentPadding(FMargin(4))
			.OnClicked_Lambda([this, TargetId, Choice, Mode]
			{
				if (Choice != Mode)
				{
					Edit(Text(TEXT("Set scalar binding mode")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
						[this, TargetId, Choice](UNexusSpatialQueryProgram& Query)
						{
							return TrySetScalarBindingMode(Query, TargetId, Choice, ActionNotice);
						});
				}
				return FReply::Handled();
			})
			[SNew(STextBlock).Text(Caption).AutoWrapText(true).Justification(ETextJustify::Center)]
		];
	}
	Rows->AddSlot().AutoHeight()[InspectorField(TEXT("ScalarMode"), Parameter, Modes)];
	if (Mode != EMode::Input)
	{
		Rows->AddSlot().AutoHeight()[bExtension
			? StageNumber(Key, Text(TEXT("Constant")), &FNexusSpatialProgramStage::ExtensionArgument)
			: StageNumber(Key, Text(TEXT("Constant")), &FNexusSpatialProgramStage::Minimum)];
	}
	if (Mode != EMode::Constant)
	{
		Rows->AddSlot().AutoHeight()[MakeInputBinding(ENexusSpatialGraphPin::ScalarIn, TEXT("ParameterInputId"), Text(TEXT("Scalar input")),
			Text(TEXT("Choose a scalar supplied by the caller.")))];
	}
	TArray<FChoice> Fixtures{{INDEX_NONE, Text(TEXT("No test case"))}};
	if (Asset.IsValid())
	{
		for (int32 Index = 0; Index < Asset->TestCases.Num(); ++Index)
		{
			Fixtures.Add({Index, FText::FromName(Asset->TestCases[Index].Label)});
		}
	}
	if (Mode != EMode::Constant)
	{
		Rows->AddSlot().AutoHeight()[Field(Text(TEXT("Preview test case")), Choices([this] { return static_cast<int64>(PreviewTestIndex); },
			MoveTemp(Fixtures), [this](int64 Index)
			{
				PreviewTestIndex = static_cast<int32>(Index);
				RequestRefresh(false);
			}))];
	}
	const double Base = Mode == EMode::Input ? 0.0 : bExtension ? Entry.ExtensionArgument : Entry.Minimum;
	const FNexusSpatialProgramTestInput* Binding = nullptr;
	if (Asset.IsValid() && Asset->TestCases.IsValidIndex(PreviewTestIndex) && Mode != EMode::Constant)
	{
		const int64 InputId = GetInputBinding(*Asset.Get(), TargetId, ENexusSpatialGraphPin::ScalarIn);
		Binding = Asset->TestCases[PreviewTestIndex].Inputs.FindByPredicate([InputId](const auto& Value)
		{
			return Value.InputId == InputId && Value.Kind == EInput::Scalar;
		});
	}
	const FText Effective = Mode == EMode::Constant || Binding
		? Text(FString::Printf(TEXT("%.4g"), Base + (Binding ? Binding->Scalar : 0.0)))
		: Text(TEXT("Choose a test case with the bound scalar input."));
	Rows->AddSlot().AutoHeight().Padding(4, 6)
	[
		SNew(STextBlock).Text(Text(FString::Printf(TEXT("Effective value: %s"), *Effective.ToString())))
			.ColorAndOpacity(FStyle::Color(TEXT("Accent"))).AutoWrapText(true)
	];
	return Section(Text(TEXT("Scalar binding")), Rows);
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
	const FNexusSpatialGraphNode* SelectedNode = GraphNode(SelectedGraphId);
	const TArray<FSpatialGraphPinDefinition> Pins = Asset.IsValid() && SelectedNode ? GetSpatialGraphPins(*Asset.Get(), *SelectedNode) : TArray<FSpatialGraphPinDefinition>();
	if (Pins.ContainsByPredicate([](const auto& Pin) { return Pin.Pin == ENexusSpatialGraphPin::ContextIn; }))
	{
		Fields->AddSlot().AutoHeight()[MakeInputBinding(ENexusSpatialGraphPin::ContextIn, TEXT("InputId"), Text(TEXT("Query input")),
			Text(Kind == EKind::MeasureCustom ? TEXT("Optional compatible point or point set.") : TEXT("Choose a compatible query input.")))];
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
		const FGuid ProducerId = SelectedGraphId;
		Fields->AddSlot().AutoHeight()[InspectorField(TEXT("OutputName"), Text(TEXT("Output name")), Name(
			[this, ProducerId]
			{
				const auto* Producer = GraphNode(ProducerId);
				return Producer ? FText::FromName(Producer->OutputName) : FText::GetEmpty();
			}, [this, ProducerId](FText Value)
			{
				const FName NewName(*Value.ToString().TrimStartAndEnd());
				const auto* Producer = GraphNode(ProducerId);
				if (Producer && Producer->OutputName != NewName)
				{
					Edit(Text(TEXT("Rename measurement output")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
						[this, ProducerId, NewName](UNexusSpatialQueryProgram& Query)
						{
							return TryRenameMeasurementOutput(Query, ProducerId, NewName, ActionNotice);
						});
				}
			}, Text(TEXT("Output name"))), Text(TEXT("Named scalar per candidate. Filters and scores can use it in this branch.")))];
		if (Entry.MetricSlot >= 0)
		{
			Fields->AddSlot().AutoHeight()[InspectorField(TEXT("MetricSlot"), Text(TEXT("Legacy slot")), Button(Text(TEXT("Use automatic allocation")), FOnClicked::CreateLambda([this, Id]
			{
				EditStage(TEXT("MetricSlot"), Id, [](auto& Changed) { Changed.MetricSlot = -1; });
				return FReply::Handled();
			})), Text(TEXT("The compiler allocates slots for named measurements.")))];
		}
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

		}
	}
	if (Kind == EKind::FilterRange || Kind == EKind::Score)
	{
		Fields->AddSlot().AutoHeight()[MakeMeasurementBinding()];
		Fields->AddSlot().AutoHeight()[StageNumber(TEXT("Maximum"), Text(TEXT("Maximum")), &FNexusSpatialProgramStage::Maximum)];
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
		[Hint(Text(TEXT("Connect child predicates to the group input. Reorder children here to control short-circuit evaluation.")))];
		const FGuid GroupId = SelectedGraphId;
		const TArray<FNexusSpatialGraphLink> Children = OrderedPredicates(GroupId);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			const FGuid ChildId = Children[Index].From;
			const FNexusSpatialGraphNode* Child = GraphNode(ChildId);
			const FText Caption = Child ? (Child->Stage.Label.IsNone() ? StageName(Child->Stage.Kind) : FText::FromName(Child->Stage.Label)) : Text(TEXT("Missing predicate"));
			Fields->AddSlot().AutoHeight().Padding(4, 2)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[Button(Caption, FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectGraphNode, ChildId))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3, 0)
				[
					SNew(SBox).IsEnabled(Index > 0)
					[Button(Text(TEXT("↑")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ReorderPredicate, GroupId, ChildId, -1))]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).IsEnabled(Index + 1 < Children.Num())
					[Button(Text(TEXT("↓")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ReorderPredicate, GroupId, ChildId, 1))]
				]
			];
		}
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
	if (Pins.ContainsByPredicate([](const auto& Pin) { return Pin.Pin == ENexusSpatialGraphPin::ScalarIn; }))
	{
		Form->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[MakeScalarBinding(Entry)];
	}
	if (Phase == EProgramPhase::Measure && Asset.IsValid())
	{
		const TArray<FMeasurementVariable> Variables = GetMeasurementVariables(*Asset.Get());
		const FMeasurementVariable* Variable = Variables.FindByPredicate([this](const FMeasurementVariable& Value) { return Value.NodeId == SelectedGraphId; });
		if (Variable)
		{
			Form->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[MakeConsumers(Variable->Consumers)];
		}
	}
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
					const EInput PreviousKind = Current->Kind;
					Apply(*Current);
					TSet<FGuid> ContextNodes;
					for (auto& Node : Query.AuthoringGraph.Nodes)
					{
						if (Node.Kind == ENexusSpatialGraphNodeKind::Context && Node.InputId == Id)
						{
							Node.Label = Current->Label;
							ContextNodes.Add(Node.Id);
						}
					}
					if (Current->Kind != PreviousKind)
					{
						for (auto& Test : Query.TestCases)
						{
							SyncTestBindings(Query, Test);
						}
						TArray<FNexusSpatialGraphLink> Recheck;
						Query.AuthoringGraph.Links.RemoveAll([&ContextNodes, &Recheck](const auto& Link)
						{
							if (ContextNodes.Contains(Link.From))
							{
								Recheck.Add(Link);
								return true;
							}
							return false;
						});
						for (const auto& Link : Recheck)
						{
							FText Reason;
							if (CanConnectSpatialGraphPins(Query, Link, Reason))
							{
								Query.AuthoringGraph.Links.Add(Link);
							}
						}
					}
					return true;
				}
				return false;
			});
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[InspectorTitle(FText::FromName(Entry.Label), Text(FString::Printf(TEXT("Query input · ID %lld"), Id)))]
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
					Text(TEXT("Supplied by the caller. Changing the type clears incompatible bindings.")))
			])
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8)
		[MakeConsumers(Asset.IsValid() ? GetInputConsumers(*Asset.Get(), Id) : TArray<FGuid>())];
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
	return Form;
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeGraphNodeInspector(const FNexusSpatialGraphNode& Node)
{
	const FGuid Id = Node.Id;
	const bool bBranch = Node.Kind == ENexusSpatialGraphNodeKind::Branch;
	const bool bComment = Node.Kind == ENexusSpatialGraphNodeKind::Comment;
	const bool bResult = Node.Kind == ENexusSpatialGraphNodeKind::Result;
	const FText Caption = Text(bBranch ? TEXT("Branch") : bComment ? TEXT("Comment") : bResult ? TEXT("Result") : TEXT("Context"));
	const FText Help = Text(bBranch ? TEXT("Connect its fallback output to the next branch. The first branch yielding candidates succeeds.")
		: bResult ? TEXT("Candidates reaching this result are returned using query result limits.")
		: bComment ? TEXT("Document a portion of the query graph.") : TEXT("This context node references a missing input. Delete it and create a typed input."));
	const TSharedRef<SVerticalBox> Form = SNew(SVerticalBox);
	Form->AddSlot().AutoHeight()[InspectorTitle(Caption, Help)];
	if (Node.Kind == ENexusSpatialGraphNodeKind::Context)
	{
		Form->AddSlot().AutoHeight()[InspectorField(TEXT("InputId"), Text(TEXT("Context input")), Hint(InputLabel(Node.InputId)))];
	}
	if (bBranch || bComment)
	{
		Form->AddSlot().AutoHeight()[InspectorField(TEXT("Label"), Text(TEXT("Label")), Name(
			[this, Id] { const auto* Current = GraphNode(Id); return Current ? FText::FromName(Current->Label) : FText::GetEmpty(); },
			[this, Id, bComment](FText Value)
			{
				const FName NewName(*Value.ToString().TrimStartAndEnd());
				if (const auto* Current = GraphNode(Id); Current && Current->Label != NewName)
				{
					Edit(Text(TEXT("Rename graph node")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
						[Id, NewName](auto& Query)
						{
							if (auto* Entry = Query.AuthoringGraph.Nodes.FindByPredicate([Id](const auto& Candidate) { return Candidate.Id == Id; }))
							{
								Entry->Label = NewName;
								return true;
							}
								return false;
							}, bComment);
					}
				}, Caption))];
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
			Footer = Button(Text(TEXT("Delete Stage")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true);
		}
		break;
	case ESelection::Input:
		if (const auto* Selected = Input(SelectedId))
		{
			Content = MakeInputInspector(*Selected);
			Footer = Button(Text(TEXT("Delete Input Definition")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteInputDefinition), false, true);
		}
		break;
	case ESelection::GraphNode:
		if (const auto* Node = GraphNode(SelectedGraphId))
		{
			Content = MakeGraphNodeInspector(*Node);
			Footer = Button(Text(TEXT("Delete Node")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::DeleteSelected), false, true);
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
		break;
	}
	InspectorContent->SetContent(Content);
	InspectorFooter->SetContent(Footer);
}
}
