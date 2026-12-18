#pragma once

#include "Engine/DataAsset.h"
#include "Math/IntPoint.h"
#include "Misc/Guid.h"
#include "Spatial/SpatialProgram.h"
#include "NexusSpatialQueryProgram.generated.h"

UENUM()
enum class ENexusSpatialProgramInputKind : uint8
{
	Point,
	PointSet,
	Scalar
};

UENUM()
enum class ENexusSpatialProgramStageKind : uint8
{
	GeneratePoint,
	GeneratePointSet,
	GenerateRing,
	GenerateGrid,
	Offset,
	Deduplicate,
	Project,
	MeasureDistance,
	MeasureHeight,
	MeasurePathDistance,
	MeasureVisibility,
	MeasureCustom,
	BeginAll,
	BeginAny,
	BeginNot,
	EndGroup,
	FilterRange,
	Score
};

UENUM()
enum class ENexusSpatialProgramReduction : uint8
{
	Minimum,
	Maximum,
	Mean
};

UENUM()
enum class ENexusSpatialProgramCurve : uint8
{
	Linear,
	Square,
	SmoothStep
};

USTRUCT()
struct FNexusSpatialProgramInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Input", meta = (ClampMin = "0", ToolTip = "Stable input ID. Zero assigns an ID on edit in the Details panel."))
	int64 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Input")
	FName Label;

	UPROPERTY(EditAnywhere, Category = "Input")
	ENexusSpatialProgramInputKind Kind = ENexusSpatialProgramInputKind::Point;
};

USTRUCT()
struct FNexusSpatialProgramStage
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Stage", meta = (ClampMin = "0", ToolTip = "Stable stage ID. Zero assigns an ID on edit in the Details panel."))
	int64 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Stage")
	FName Label;

	UPROPERTY(EditAnywhere, Category = "Stage")
	ENexusSpatialProgramStageKind Kind = ENexusSpatialProgramStageKind::GeneratePoint;

	UPROPERTY(EditAnywhere, Category = "Stage", meta = (ClampMin = "0", EditConditionHides,
		ToolTip = "Stable ID from the Inputs list. Use zero only when a custom measurement has no context input.",
		EditCondition = "Kind == ENexusSpatialProgramStageKind::GeneratePoint || Kind == ENexusSpatialProgramStageKind::GeneratePointSet || Kind == ENexusSpatialProgramStageKind::GenerateRing || Kind == ENexusSpatialProgramStageKind::GenerateGrid || Kind == ENexusSpatialProgramStageKind::MeasureDistance || Kind == ENexusSpatialProgramStageKind::MeasureHeight || Kind == ENexusSpatialProgramStageKind::MeasurePathDistance || Kind == ENexusSpatialProgramStageKind::MeasureVisibility || Kind == ENexusSpatialProgramStageKind::MeasureCustom"))
	int64 InputId = 0;

	UPROPERTY(EditAnywhere, Category = "Measurement", meta = (ClampMin = "0", ClampMax = "15", EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::MeasureDistance || Kind == ENexusSpatialProgramStageKind::MeasureHeight || Kind == ENexusSpatialProgramStageKind::MeasurePathDistance || Kind == ENexusSpatialProgramStageKind::MeasureVisibility || Kind == ENexusSpatialProgramStageKind::MeasureCustom || Kind == ENexusSpatialProgramStageKind::FilterRange || Kind == ENexusSpatialProgramStageKind::Score"))
	int32 MetricSlot = 0;

	UPROPERTY(EditAnywhere, Category = "Measurement", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::MeasureDistance || Kind == ENexusSpatialProgramStageKind::MeasurePathDistance || Kind == ENexusSpatialProgramStageKind::MeasureVisibility"))
	ENexusSpatialProgramReduction Reduction = ENexusSpatialProgramReduction::Minimum;

	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (ClampMin = "1", ClampMax = "128", EditConditionHides,
		ToolTip = "Number of ring samples, or number of samples along one side of the grid.",
		EditCondition = "Kind == ENexusSpatialProgramStageKind::GenerateRing || Kind == ENexusSpatialProgramStageKind::GenerateGrid"))
	int32 Samples = 8;

	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (ClampMin = "0", Units = "m", EditConditionHides,
		ToolTip = "Ring radius, grid spacing, or maximum navigation projection distance.",
		EditCondition = "Kind == ENexusSpatialProgramStageKind::GenerateRing || Kind == ENexusSpatialProgramStageKind::GenerateGrid || Kind == ENexusSpatialProgramStageKind::Project"))
	double Distance = 1.0;

	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::Offset", Units = "m"))
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Range", meta = (ClampMin = "0", EditConditionHides,
		ToolTip = "Optional scalar input ID. Its value offsets the minimum or the custom measurement argument. Zero uses the authored value.",
		EditCondition = "Kind == ENexusSpatialProgramStageKind::FilterRange || Kind == ENexusSpatialProgramStageKind::Score || Kind == ENexusSpatialProgramStageKind::MeasureCustom"))
	int64 ParameterInputId = 0;

	UPROPERTY(EditAnywhere, Category = "Range", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::FilterRange || Kind == ENexusSpatialProgramStageKind::Score"))
	double Minimum = 0.0;

	UPROPERTY(EditAnywhere, Category = "Range", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::FilterRange || Kind == ENexusSpatialProgramStageKind::Score"))
	double Maximum = 1.0;

	UPROPERTY(EditAnywhere, Category = "Score", meta = (ClampMin = "0.001", EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::Score"))
	double Weight = 1.0;

	UPROPERTY(EditAnywhere, Category = "Score", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::Score"))
	ENexusSpatialProgramCurve Curve = ENexusSpatialProgramCurve::Linear;

	UPROPERTY(EditAnywhere, Category = "Score", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::Score"))
	bool bPreferLowerValues = false;

	UPROPERTY(EditAnywhere, Category = "Extension", meta = (ClampMin = "1", EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::MeasureCustom"))
	int64 ExtensionId = 1;

	UPROPERTY(EditAnywhere, Category = "Extension", meta = (ClampMin = "1", ClampMax = "65535", EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramStageKind::MeasureCustom"))
	int32 ExtensionVersion = 1;

	UPROPERTY(EditAnywhere, Category = "Extension", meta = (EditConditionHides,
		ToolTip = "Numeric argument passed to the registered measurement. Units are defined by the extension.",
		EditCondition = "Kind == ENexusSpatialProgramStageKind::MeasureCustom"))
	double ExtensionArgument = 0.0;
};

USTRUCT()
struct FNexusSpatialProgramBranch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Branch")
	FName Label;

	UPROPERTY(EditAnywhere, Category = "Branch", meta = (TitleProperty = "Label"))
	TArray<FNexusSpatialProgramStage> Stages;
};

UENUM()
enum class ENexusSpatialGraphNodeKind : uint8
{
	Root, Branch, Result, Context, Stage, Comment
};

UENUM()
enum class ENexusSpatialGraphPin : uint8
{
	FallbackIn, FallbackOut, FlowIn, FlowOut, ContextOut, ContextIn,
	MetricOut, MetricIn, ScalarIn, PredicateOut, PredicateIn
};

UENUM()
enum class ENexusSpatialScalarBindingMode : uint8
{
	Legacy,
	Constant,
	Input,
	ConstantPlusInput
};

USTRUCT()
struct FNexusSpatialGraphNode
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid Id;

	UPROPERTY()
	ENexusSpatialGraphNodeKind Kind = ENexusSpatialGraphNodeKind::Stage;

	UPROPERTY()
	FName Label;

	UPROPERTY()
	int64 InputId = 0;

	UPROPERTY()
	FNexusSpatialProgramStage Stage;

	// Authoring aliases and parameter presentation do not change the cooked layout.
	UPROPERTY()
	FName OutputName;

	UPROPERTY()
	ENexusSpatialScalarBindingMode ScalarMode = ENexusSpatialScalarBindingMode::Legacy;

	// Composite nodes lower to a begin and an end stage. Preserve both stable IDs.
	UPROPERTY()
	int64 GroupEndId = 0;

	UPROPERTY()
	FIntPoint Position = FIntPoint::ZeroValue;

	UPROPERTY()
	FIntPoint Size = FIntPoint(300, 160);
};

USTRUCT()
struct FNexusSpatialGraphLink
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid From;

	UPROPERTY()
	ENexusSpatialGraphPin FromPin = ENexusSpatialGraphPin::FlowOut;

	UPROPERTY()
	FGuid To;

	UPROPERTY()
	ENexusSpatialGraphPin ToPin = ENexusSpatialGraphPin::FlowIn;

	// Predicate inputs are ordered, because filter groups short-circuit.
	UPROPERTY()
	int32 Order = 0;
};

USTRUCT()
struct FNexusSpatialQueryGraph
{
	GENERATED_BODY()

	static constexpr int32 CurrentVersion = 1;
	static constexpr int32 CurrentLayoutVersion = 1;

	// Zero identifies the original ordered-array authoring format.
	UPROPERTY()
	int32 Version = 0;

	// Presentation can evolve independently of graph semantics.
	UPROPERTY()
	int32 LayoutVersion = 0;

	UPROPERTY()
	TArray<FNexusSpatialGraphNode> Nodes;

	UPROPERTY()
	TArray<FNexusSpatialGraphLink> Links;
};

UENUM()
enum class ENexusSpatialProgramExpectedStatus : uint8
{
	Ready,
	Empty
};

USTRUCT()
struct FNexusSpatialProgramTestInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test Input", meta = (ClampMin = "1"))
	int64 InputId = 1;

	UPROPERTY(EditAnywhere, Category = "Test Input")
	ENexusSpatialProgramInputKind Kind = ENexusSpatialProgramInputKind::Point;

	UPROPERTY(EditAnywhere, Category = "Test Input", meta = (Units = "m", EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramInputKind::Point"))
	FVector Point = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Test Input", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramInputKind::PointSet", ToolTip = "Point set coordinates in metres."))
	TArray<FVector> Points;

	UPROPERTY(EditAnywhere, Category = "Test Input", meta = (EditConditionHides,
		EditCondition = "Kind == ENexusSpatialProgramInputKind::Scalar"))
	double Scalar = 0.0;
};

USTRUCT()
struct FNexusSpatialProgramTestCase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test Case")
	FName Label;

	UPROPERTY(EditAnywhere, Category = "Test Case", meta = (Units = "m"))
	FVector Origin = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Test Case", meta = (TitleProperty = "InputId"))
	TArray<FNexusSpatialProgramTestInput> Inputs;

	UPROPERTY(EditAnywhere, Category = "Expectation")
	ENexusSpatialProgramExpectedStatus ExpectedStatus = ENexusSpatialProgramExpectedStatus::Ready;

	UPROPERTY(EditAnywhere, Category = "Expectation", meta = (EditConditionHides,
		EditCondition = "ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready"))
	bool bCheckWinner = false;

	UPROPERTY(EditAnywhere, Category = "Expectation", meta = (Units = "m", EditConditionHides,
		EditCondition = "bCheckWinner && ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready"))
	FVector ExpectedWinner = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Expectation", meta = (ClampMin = "0", Units = "m", EditConditionHides,
		EditCondition = "bCheckWinner && ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready"))
	double Tolerance = 0.01;
};

#if WITH_EDITOR
namespace Nexus::Spatial
{
struct FSpatialProgramWork;
struct FSpatialProgramWorkResult;

// Editor automation can supply deterministic, synchronous world observations.
// Evaluate must finish within the call and must never start work that needs polling.
struct FSpatialProgramTestProvider
{
	using FSupports = bool (*)(const void* UserData, ESpatialProgramOp Op, std::uint32_t ExtensionId, std::uint16_t ExtensionVersion) noexcept;
	using FEvaluate = ESpatialStatus (*)(void* UserData, const FSpatialProgramWork& Work, FSpatialProgramWorkResult& Out) noexcept;

	FSupports Supports = nullptr;
	FEvaluate Evaluate = nullptr;
	void* UserData = nullptr;
};
}
#endif

UCLASS()
class NEXUSAI_API UNexusSpatialQueryProgram final : public UDataAsset
{
	GENERATED_BODY()

public:
	virtual void Serialize(FArchive& Ar) override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;

	// Acquire on the game thread. The owned revision may outlive the asset.
	[[nodiscard]] Nexus::Spatial::FSpatialProgramLease AcquireRevision() const { return Active; }
	[[nodiscard]] Nexus::Spatial::FSpatialProgramDiagnostic InstallCooked(TConstArrayView<uint8> Bytes);

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	[[nodiscard]] Nexus::Spatial::FSpatialProgramDiagnostic CookAuthoring(Nexus::Spatial::FSpatialProgramLease& Out) const;
	[[nodiscard]] Nexus::Spatial::FSpatialProgramDiagnostic RecookAuthoring();
	// Convert legacy stage arrays to a persistent graph on demand.
	[[nodiscard]] bool EnsureAuthoringGraph(FText& OutError);

	UFUNCTION(CallInEditor, Category = "Authoring")
	void ValidateQueryProgram();

	// Runs one authored case against the portable executor, optionally with synchronous fixture observations.
	[[nodiscard]] bool RunTestCase(int32 Index, FString& OutReport,
		const Nexus::Spatial::FSpatialProgramTestProvider* Provider = nullptr) const;

	UFUNCTION(CallInEditor, Category = "Test Cases")
	void RunQueryTests();
#endif

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Identity", meta = (ClampMin = "1"))
	int64 QueryId = 1;

	UPROPERTY(EditAnywhere, Category = "Identity", meta = (ClampMin = "1"))
	int64 Revision = 1;

	UPROPERTY(EditAnywhere, Category = "Authoring", meta = (TitleProperty = "Label"))
	TArray<FNexusSpatialProgramInput> Inputs;

	UPROPERTY(EditAnywhere, Category = "Authoring", meta = (TitleProperty = "Label", ToolTip = "Ordered alternatives. The next branch only runs if the current branch completes without matches."))
	TArray<FNexusSpatialProgramBranch> Branches;

	UPROPERTY()
	FNexusSpatialQueryGraph AuthoringGraph;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "128"))
	int32 CandidateLimit = 128;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "16"))
	int32 ResultLimit = 3;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "1024"))
	int32 RayLimit = 128;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "2048"))
	int32 SearchNodeLimit = 2048;

	UPROPERTY(VisibleAnywhere, Transient, Category = "Authoring")
	FString ValidationResult;

	UPROPERTY(EditAnywhere, Category = "Test Cases", meta = (TitleProperty = "Label",
		ToolTip = "Deterministic editor tests use the cooked program without world navigation or physics providers."))
	TArray<FNexusSpatialProgramTestCase> TestCases;

	UPROPERTY(VisibleAnywhere, Transient, Category = "Test Cases", meta = (MultiLine = "true"))
	FString TestResults;
#endif

private:
	void ReadPayload(FArchive& Ar);
	void WritePayload(FArchive& Ar) const;

	static constexpr uint32 ArchiveVersion = 1;
	Nexus::Spatial::FSpatialProgramLease Active;
#if WITH_EDITOR
	bool bFailedPreSaveCook = false;
#endif
};
