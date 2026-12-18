#include "Spatial/NexusSpatialQueryProgram.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "Serialization/Archive.h"
#include "Spatial/SpatialProgramJob.h"
#include "UObject/LinkerLoad.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UnrealType.h"

#include <array>
#include <limits>

using namespace Nexus::Spatial;

DEFINE_LOG_CATEGORY_STATIC(LogNexusSpatialQueryProgram, Log, All);

namespace
{
class FProgramArchiveBounds
{
public:
	FProgramArchiveBounds(FArchive& Ar, const UObject& Asset)
		: Total(Ar.TotalSize()), bCooked(Ar.IsLoadingFromCookedPackage())
	{
		if (const FLinker* ArchiveLinker = Ar.GetLinker())
		{
			bRequiresExport = true;
			const FLinkerLoad* Linker = Asset.GetLinker();
			const int32 Index = Asset.GetLinkerIndex();
			if (!Linker || Linker != ArchiveLinker || !Linker->ExportMap.IsValidIndex(Index))
			{
				return;
			}
			const FObjectExport& Export = Linker->ExportMap[Index];
			if (Export.Object != &Asset || Export.SerialOffset < 0 || Export.SerialSize < 0
				|| Export.SerialSize > std::numeric_limits<int64>::max() - Export.SerialOffset)
			{
				return;
			}
			const int64 End = Export.SerialOffset + Export.SerialSize;
			if (Total < 0 || End <= Total)
			{
				ExportStart = Export.SerialOffset;
				ExportEnd = End;
			}
		}
	}

	[[nodiscard]] bool CanRead(int64 Position, int64 Size, bool bFinal = false) const
	{
		if (bRequiresExport)
		{
			return ExportEnd >= 0 && Position >= ExportStart && Position <= ExportEnd
				&& (bFinal ? Size == ExportEnd - Position : Size <= ExportEnd - Position);
		}
		return Position < 0 || Total < 0
			|| (Position <= Total && (bFinal && bCooked ? Size == Total - Position : Size <= Total - Position));
	}

	void Reject(FArchive& Ar) const
	{
		if (ExportEnd >= 0)
		{
			Ar.Seek(ExportEnd);
		}
		Ar.SetError();
	}

private:
	int64 Total = -1;
	int64 ExportStart = -1;
	int64 ExportEnd = -1;
	bool bRequiresExport = false;
	bool bCooked = false;
};

#if WITH_EDITOR
constexpr uint8 NoSlot = FSpatialProgramLimits::NoSlot;

#define NEXUS_SPATIAL_AUTHORING_ENUM(Authoring, Portable, Value) \
	static_assert(static_cast<uint8>(Authoring::Value) == static_cast<uint8>(Portable::Value))
using EInputKind = ENexusSpatialProgramInputKind;
NEXUS_SPATIAL_AUTHORING_ENUM(EInputKind, ESpatialProgramInputKind, Point);
NEXUS_SPATIAL_AUTHORING_ENUM(EInputKind, ESpatialProgramInputKind, PointSet);
NEXUS_SPATIAL_AUTHORING_ENUM(EInputKind, ESpatialProgramInputKind, Scalar);
using EStageKind = ENexusSpatialProgramStageKind;
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, GeneratePoint);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, GeneratePointSet);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, GenerateRing);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, GenerateGrid);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, Offset);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, Deduplicate);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, Project);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, MeasureDistance);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, MeasureHeight);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, MeasurePathDistance);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, MeasureVisibility);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, MeasureCustom);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, BeginAll);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, BeginAny);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, BeginNot);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, EndGroup);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, FilterRange);
NEXUS_SPATIAL_AUTHORING_ENUM(EStageKind, ESpatialProgramOp, Score);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramReduction, ESpatialProgramReduction, Minimum);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramReduction, ESpatialProgramReduction, Maximum);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramReduction, ESpatialProgramReduction, Mean);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramCurve, ESpatialProgramCurve, Linear);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramCurve, ESpatialProgramCurve, Square);
NEXUS_SPATIAL_AUTHORING_ENUM(ENexusSpatialProgramCurve, ESpatialProgramCurve, SmoothStep);
#undef NEXUS_SPATIAL_AUTHORING_ENUM

bool InPositiveRange(int64 Value, uint64 Limit)
{
	return Value > 0 && static_cast<uint64>(Value) <= Limit;
}

bool FindSlot(TConstArrayView<FNexusSpatialProgramInput> Inputs, int64 Id, uint8& Out)
{
	if (Id == 0)
	{
		Out = NoSlot;
		return true;
	}
	for (int32 Index = 0; Index < Inputs.Num(); ++Index)
	{
		if (Inputs[Index].Id == Id)
		{
			Out = static_cast<uint8>(Index);
			return true;
		}
	}
	return false;
}

bool ConvertStage(TConstArrayView<FNexusSpatialProgramInput> Inputs, const FNexusSpatialProgramStage& In, FSpatialProgramStage& Out)
{
	if (!InPositiveRange(In.Id, MAX_uint32) || In.Kind > EStageKind::Score)
	{
		return false;
	}
	Out.Id = static_cast<uint32>(In.Id);
	Out.Op = static_cast<ESpatialProgramOp>(In.Kind);
	const bool bGenerator = In.Kind <= EStageKind::GenerateGrid;
	const bool bMeasurement = In.Kind >= EStageKind::MeasureDistance && In.Kind <= EStageKind::MeasureCustom;
	const bool bUsesMetric = bMeasurement || In.Kind == EStageKind::FilterRange || In.Kind == EStageKind::Score;
	if ((bGenerator || bMeasurement) && !FindSlot(Inputs, In.InputId, Out.Input))
	{
		return false;
	}
	if (bUsesMetric)
	{
		if (In.MetricSlot < 0 || In.MetricSlot >= static_cast<int32>(FSpatialProgramLimits::MaxMetrics))
		{
			return false;
		}
		Out.Metric = static_cast<uint8>(In.MetricSlot);
	}

	switch (In.Kind)
	{
	case EStageKind::GenerateRing:
	case EStageKind::GenerateGrid:
		if (!InPositiveRange(In.Samples, FSpatialProgramLimits::MaxCandidates))
		{
			return false;
		}
		Out.Count = static_cast<uint16>(In.Samples);
		Out.A = In.Distance;
		break;
	case EStageKind::Offset:
		Out.A = In.Offset.X;
		Out.B = In.Offset.Y;
		Out.C = In.Offset.Z;
		break;
	case EStageKind::Project:
		Out.A = In.Distance;
		break;
	case EStageKind::MeasureDistance:
	case EStageKind::MeasurePathDistance:
	case EStageKind::MeasureVisibility:
		if (In.Reduction > ENexusSpatialProgramReduction::Mean)
		{
			return false;
		}
		Out.Reduction = static_cast<ESpatialProgramReduction>(In.Reduction);
		break;
	case EStageKind::MeasureCustom:
		if (!InPositiveRange(In.ExtensionId, MAX_uint32) || !InPositiveRange(In.ExtensionVersion, MAX_uint16)
			|| !FindSlot(Inputs, In.ParameterInputId, Out.Parameter))
		{
			return false;
		}
		Out.ExtensionId = static_cast<uint32>(In.ExtensionId);
		Out.ExtensionVersion = static_cast<uint16>(In.ExtensionVersion);
		Out.A = In.ExtensionArgument;
		break;
	case EStageKind::FilterRange:
	case EStageKind::Score:
		if (!FindSlot(Inputs, In.ParameterInputId, Out.Parameter))
		{
			return false;
		}
		Out.A = In.Minimum;
		Out.B = In.Maximum;
		if (In.Kind == EStageKind::Score)
		{
			if (In.Curve > ENexusSpatialProgramCurve::SmoothStep)
			{
				return false;
			}
			Out.C = In.Weight;
			Out.Curve = static_cast<ESpatialProgramCurve>(In.Curve);
			Out.bInverse = In.bPreferLowerValues;
		}
		break;
	default:
		break;
	}
	return true;
}

class FProgramTestProviderAdapter final : public ISpatialProgramProvider
{
public:
	explicit FProgramTestProviderAdapter(const FSpatialProgramTestProvider& InProvider) : Provider(InProvider) {}

	virtual bool Supports(ESpatialProgramOp Op, std::uint32_t ExtensionId, std::uint16_t ExtensionVersion) const noexcept override
	{
		return Provider.Evaluate && (!Provider.Supports || Provider.Supports(Provider.UserData, Op, ExtensionId, ExtensionVersion));
	}

	virtual ESpatialStatus Begin(const FSpatialProgramWork& Work, std::uint64_t&, FSpatialProgramWorkResult& Out) noexcept override
	{
		const ESpatialStatus Status = Provider.Evaluate(Provider.UserData, Work, Out);
		return Status == ESpatialStatus::Pending ? ESpatialStatus::InvalidInput : Status;
	}

	virtual ESpatialStatus Poll(std::uint64_t, FSpatialProgramWorkResult&) noexcept override
	{
		return ESpatialStatus::InvalidInput;
	}

	virtual void RequestCancel(std::uint64_t) noexcept override {}

private:
	const FSpatialProgramTestProvider& Provider;
};

const TCHAR* ProgramStatusText(ESpatialStatus Status)
{
	switch (Status)
	{
	case ESpatialStatus::Ready:
		return TEXT("Ready");
	case ESpatialStatus::Empty:
		return TEXT("Empty");
	case ESpatialStatus::Unavailable:
		return TEXT("Required provider is unavailable");
	case ESpatialStatus::Cancelled:
		return TEXT("Cancelled");
	case ESpatialStatus::InvalidInput:
		return TEXT("Invalid definition");
	case ESpatialStatus::Capacity:
		return TEXT("Query exceeds capacity");
	case ESpatialStatus::AllocationFailure:
		return TEXT("Could not allocate the cooked program");
	case ESpatialStatus::UnsupportedVersion:
		return TEXT("Unsupported program version");
	default:
		return TEXT("Preparation failed");
	}
}
#endif
}

void UNexusSpatialQueryProgram::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	if (Ar.IsObjectReferenceCollector())
	{
		return;
	}
	if (Ar.IsLoading())
	{
		ReadPayload(Ar);
	}
	else if (Ar.IsSaving() && !Ar.IsError())
	{
		WritePayload(Ar);
	}
}

void UNexusSpatialQueryProgram::ReadPayload(FArchive& Ar)
{
	const FProgramArchiveBounds Bounds(Ar, *this);
	if (Ar.IsError() || !Bounds.CanRead(Ar.Tell(), 2 * sizeof(uint32)))
	{
		Bounds.Reject(Ar);
		return;
	}
	uint32 Version = 0;
	uint32 Count = 0;
	Ar << Version;
	Ar << Count;
	if (Ar.IsError() || Version != ArchiveVersion || Count > FSpatialProgramLimits::MaxBytes
		|| !Bounds.CanRead(Ar.Tell(), Count, true))
	{
		Bounds.Reject(Ar);
		return;
	}
	if (Count == 0)
	{
		if (Ar.IsLoadingFromCookedPackage() || (Active && !Ar.IsTransacting()))
		{
			Bounds.Reject(Ar);
		}
		else
		{
			Active.reset();
		}
		return;
	}
	std::array<uint8, FSpatialProgramLimits::MaxBytes> Bytes;
	Ar.Serialize(Bytes.data(), Count);
	if (Ar.IsError() || InstallCooked({Bytes.data(), static_cast<int32>(Count)}).Status != ESpatialStatus::Ready)
	{
		Bounds.Reject(Ar);
	}
}

void UNexusSpatialQueryProgram::WritePayload(FArchive& Ar) const
{
#if WITH_EDITOR
	if (Ar.IsCooking() && (bFailedPreSaveCook || !Active))
	{
		Ar.SetError();
		return;
	}
#endif
	const auto Bytes = Active ? Active->GetBytes() : std::span<const std::byte>{};
	if (Bytes.size() > FSpatialProgramLimits::MaxBytes)
	{
		Ar.SetError();
		return;
	}
	uint32 Version = ArchiveVersion;
	uint32 Count = static_cast<uint32>(Bytes.size());
	Ar << Version;
	Ar << Count;
	if (Count > 0 && !Ar.IsError())
	{
		std::array<std::byte, FSpatialProgramLimits::MaxBytes> Copy;
		FMemory::Memcpy(Copy.data(), Bytes.data(), Count);
		Ar.Serialize(Copy.data(), Count);
	}
}

FSpatialProgramDiagnostic UNexusSpatialQueryProgram::InstallCooked(TConstArrayView<uint8> Bytes)
{
	return FSpatialProgram::Decode(std::as_bytes(std::span{Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())}), Active);
}

void UNexusSpatialQueryProgram::PreSave(FObjectPreSaveContext SaveContext)
{
#if WITH_EDITOR
	const FSpatialProgramDiagnostic Diagnostic = RecookAuthoring();
	bFailedPreSaveCook = SaveContext.IsCooking() && Diagnostic.Status != ESpatialStatus::Ready;
	if (bFailedPreSaveCook)
	{
		UE_LOG(LogNexusSpatialQueryProgram, Error, TEXT("%s cannot cook spatial query program: %s (stage %u)."),
			*GetPathName(), ProgramStatusText(Diagnostic.Status), Diagnostic.StageId);
	}
	else if (Diagnostic.Status != ESpatialStatus::Ready)
	{
		UE_LOG(LogNexusSpatialQueryProgram, Warning, TEXT("%s kept its previous spatial query program: %s (stage %u)."),
			*GetPathName(), ProgramStatusText(Diagnostic.Status), Diagnostic.StageId);
	}
#endif
	Super::PreSave(SaveContext);
}

#if WITH_EDITOR
void UNexusSpatialQueryProgram::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	TSet<int64> OccupiedInputIds;
	for (const FNexusSpatialProgramInput& Input : Inputs)
	{
		if (Input.Id > 0)
		{
			OccupiedInputIds.Add(Input.Id);
		}
	}
	for (const FNexusSpatialGraphNode& Node : AuthoringGraph.Nodes)
	{
		if (Node.Kind == ENexusSpatialGraphNodeKind::Context && Node.InputId > 0)
		{
			OccupiedInputIds.Add(Node.InputId);
		}
	}
	for (const FNexusSpatialProgramTestCase& Test : TestCases)
	{
		for (const FNexusSpatialProgramTestInput& Binding : Test.Inputs)
		{
			if (Binding.InputId > 0)
			{
				OccupiedInputIds.Add(Binding.InputId);
			}
		}
	}
	int64 NextInputId = 1;
	for (FNexusSpatialProgramInput& Input : Inputs)
	{
		if (Input.Id == 0)
		{
			while (OccupiedInputIds.Contains(NextInputId))
			{
				++NextInputId;
			}
			Input.Id = NextInputId++;
		}
	}

	TSet<int64> OccupiedIds;
	for (const FNexusSpatialProgramBranch& Branch : Branches)
	{
		for (const FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			if (Stage.Id > 0)
			{
				OccupiedIds.Add(Stage.Id);
			}
		}
	}
	int64 Next = 1;
	for (FNexusSpatialProgramBranch& Branch : Branches)
	{
		for (FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			if (Stage.Id == 0)
			{
				while (OccupiedIds.Contains(Next))
				{
					++Next;
				}
				Stage.Id = Next++;
			}
		}
	}
	ValidationResult = TEXT("Edited. Validate Query Program to check the current definition.");
	Super::PostEditChangeProperty(Event);
}

bool UNexusSpatialQueryProgram::EnsureAuthoringGraph(FText& OutError)
{
	if (AuthoringGraph.Version == FNexusSpatialQueryGraph::CurrentVersion)
	{
		FNexusSpatialQueryGraph Candidate = AuthoringGraph;
		if (NormalizeSpatialGraphAuthoringMetadata(Candidate))
		{
			Modify(false);
			AuthoringGraph = MoveTemp(Candidate);
			MarkPackageDirty();
		}
		OutError = FText::GetEmpty();
		return true;
	}
	if (AuthoringGraph.Version != 0)
	{
		OutError = NSLOCTEXT("NexusSpatial", "GraphVersionUnsupported", "The authoring graph version is unsupported.");
		return false;
	}
	FNexusSpatialQueryGraph Candidate;
	if (!BuildLegacySpatialGraph(*this, Candidate, OutError))
	{
		return false;
	}
	if (Candidate.Version != FNexusSpatialQueryGraph::CurrentVersion)
	{
		OutError = NSLOCTEXT("NexusSpatial", "GraphMigrationInvalid", "The converted graph has an invalid version.");
		return false;
	}
	Modify(false);
	AuthoringGraph = MoveTemp(Candidate);
	Branches.Reset();
	ValidationResult = TEXT("Graph created. Validate Query Program to check the definition.");
	MarkPackageDirty();
	return true;
}

FSpatialProgramDiagnostic UNexusSpatialQueryProgram::CookAuthoring(FSpatialProgramLease& Out) const
{
	using FLimits = FSpatialProgramLimits;
	if (QueryId <= 0 || Revision <= 0
		|| !InPositiveRange(CandidateLimit, FLimits::MaxCandidates) || !InPositiveRange(ResultLimit, FLimits::MaxResults)
		|| !InPositiveRange(RayLimit, FLimits::MaxRays) || !InPositiveRange(SearchNodeLimit, FLimits::MaxSearchNodes))
	{
		return {ESpatialStatus::InvalidInput};
	}
	if (Inputs.Num() > static_cast<int32>(FLimits::MaxInputs))
	{
		return {ESpatialStatus::Capacity};
	}
	TArray<FNexusSpatialProgramBranch> LoweredBranches;
	TConstArrayView<FNexusSpatialProgramBranch> AuthoringBranches(Branches);
	if (AuthoringGraph.Version != 0)
	{
		if (AuthoringGraph.Version != FNexusSpatialQueryGraph::CurrentVersion)
		{
			return {ESpatialStatus::UnsupportedVersion};
		}
		TArray<FSpatialGraphIssue> Issues;
		if (!CompileSpatialGraphAuthoring(*this, LoweredBranches, Issues))
		{
			const int64 FailedStage = Issues.IsEmpty() ? 0 : Issues[0].StageId;
			return {ESpatialStatus::InvalidInput, InPositiveRange(FailedStage, MAX_uint32) ? static_cast<uint32>(FailedStage) : 0U};
		}
		AuthoringBranches = TConstArrayView<FNexusSpatialProgramBranch>(LoweredBranches);
	}
	if (AuthoringBranches.Num() > static_cast<int32>(FLimits::MaxBranches))
	{
		return {ESpatialStatus::Capacity};
	}

	std::array<FSpatialProgramInputSlot, FLimits::MaxInputs> Slots;
	std::array<FSpatialProgramBranch, FLimits::MaxBranches> Ranges;
	std::array<FSpatialProgramStage, FLimits::MaxStages> CookedStages;
	std::size_t InputCount = 0, BranchCount = 0, StageCount = 0;
	for (const FNexusSpatialProgramInput& Input : Inputs)
	{
		if (!InPositiveRange(Input.Id, MAX_uint32) || Input.Kind > ENexusSpatialProgramInputKind::Scalar)
		{
			return {ESpatialStatus::InvalidInput};
		}
		Slots[InputCount++] = {static_cast<uint32>(Input.Id), static_cast<ESpatialProgramInputKind>(Input.Kind)};
	}
	for (const FNexusSpatialProgramBranch& Branch : AuthoringBranches)
	{
		const auto Count = static_cast<std::size_t>(Branch.Stages.Num());
		if (Count > FLimits::MaxStages - StageCount)
		{
			return {ESpatialStatus::Capacity};
		}
		Ranges[BranchCount++] = {static_cast<uint16>(StageCount), static_cast<uint16>(Count)};
		for (const FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			if (!ConvertStage(Inputs, Stage, CookedStages[StageCount]))
			{
				return {ESpatialStatus::InvalidInput, InPositiveRange(Stage.Id, MAX_uint32) ? static_cast<uint32>(Stage.Id) : 0U};
			}
			++StageCount;
		}
	}
	const FSpatialProgramDefinition Definition{
		static_cast<uint64>(QueryId), static_cast<uint64>(Revision),
		static_cast<uint16>(CandidateLimit), static_cast<uint16>(ResultLimit),
		static_cast<uint16>(RayLimit), static_cast<uint16>(SearchNodeLimit),
		std::span{Slots}.first(InputCount), std::span{Ranges}.first(BranchCount), std::span{CookedStages}.first(StageCount)
	};
	return FSpatialProgram::Cook(Definition, Out);
}

FSpatialProgramDiagnostic UNexusSpatialQueryProgram::RecookAuthoring()
{
	return CookAuthoring(Active);
}

void UNexusSpatialQueryProgram::ValidateQueryProgram()
{
	FSpatialProgramLease Candidate;
	const FSpatialProgramDiagnostic Diagnostic = CookAuthoring(Candidate);
	if (Diagnostic.Status != ESpatialStatus::Ready && AuthoringGraph.Version == FNexusSpatialQueryGraph::CurrentVersion)
	{
		TArray<FNexusSpatialProgramBranch> Lowered;
		TArray<FSpatialGraphIssue> Issues;
		if (!CompileSpatialGraphAuthoring(*this, Lowered, Issues) && !Issues.IsEmpty())
		{
			ValidationResult = Issues[0].Message.ToString();
			return;
		}
	}
	ValidationResult = Diagnostic.Status == ESpatialStatus::Ready
		? FString::Printf(TEXT("Valid. Cooked program: %llu bytes."), static_cast<unsigned long long>(Candidate->GetBytes().size()))
		: FString::Printf(TEXT("%s (stage ID %u)."), ProgramStatusText(Diagnostic.Status), Diagnostic.StageId);
}

bool UNexusSpatialQueryProgram::RunTestCase(int32 Index, FString& OutReport, const FSpatialProgramTestProvider* Provider) const
{
	if (!TestCases.IsValidIndex(Index))
	{
		OutReport = TEXT("Invalid test case index.");
		return false;
	}
	const FNexusSpatialProgramTestCase& Case = TestCases[Index];
	const FString Label = Case.Label.IsNone() ? FString::Printf(TEXT("Case %d"), Index + 1) : Case.Label.ToString();
	const auto Fail = [&OutReport, &Label](const FString& Reason)
	{
		OutReport = FString::Printf(TEXT("%s: %s"), *Label, *Reason);
		return false;
	};
	const bool bCheckWinner = Case.ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready && Case.bCheckWinner;
	if ((Case.ExpectedStatus != ENexusSpatialProgramExpectedStatus::Ready && Case.ExpectedStatus != ENexusSpatialProgramExpectedStatus::Empty)
		|| (bCheckWinner && (!FMath::IsFinite(Case.Tolerance) || Case.Tolerance < 0.0 || Case.ExpectedWinner.ContainsNaN())))
	{
		return Fail(TEXT("Invalid result expectation."));
	}

	FSpatialProgramLease Cooked;
	const FSpatialProgramDiagnostic CookResult = CookAuthoring(Cooked);
	if (CookResult.Status != ESpatialStatus::Ready)
	{
		return Fail(FString::Printf(TEXT("Cook failed: %s (stage ID %u)."),
			ProgramStatusText(CookResult.Status), CookResult.StageId));
	}
	FSpatialProgramLease Program;
	const FSpatialProgramDiagnostic DecodeResult = FSpatialProgram::Decode(Cooked->GetBytes(), Program);
	if (DecodeResult.Status != ESpatialStatus::Ready)
	{
		return Fail(FString::Printf(TEXT("Cooked program could not be decoded: %s (stage ID %u)."),
			ProgramStatusText(DecodeResult.Status), DecodeResult.StageId));
	}

	using FLimits = FSpatialProgramLimits;
	const auto ProgramInputs = Program->GetDefinition().Inputs;
	if (static_cast<std::size_t>(Case.Inputs.Num()) != ProgramInputs.size())
	{
		return Fail(TEXT("Provide one binding for each declared input."));
	}
	std::array<FSpatialProgramInputValue, FLimits::MaxInputs> Values{};
	std::array<std::array<FSpatialPoint, FLimits::MaxPointSet>, FLimits::MaxInputs> Points;
	for (std::size_t Slot = 0; Slot < ProgramInputs.size(); ++Slot)
	{
		const FSpatialProgramInputSlot& Expected = ProgramInputs[Slot];
		const FNexusSpatialProgramTestInput* Binding = Case.Inputs.FindByPredicate([&Expected](const FNexusSpatialProgramTestInput& Input)
		{
			return Input.InputId == Expected.Id;
		});
		if (!Binding || static_cast<ESpatialProgramInputKind>(Binding->Kind) != Expected.Kind)
		{
			return Fail(FString::Printf(TEXT("Missing or incorrectly typed binding for input ID %u."), Expected.Id));
		}

		FSpatialProgramInputValue& Value = Values[Slot];
		Value.Id = Expected.Id;
		Value.Kind = Expected.Kind;
		if (Value.Kind == ESpatialProgramInputKind::Point)
		{
			Value.Point = {Binding->Point.X, Binding->Point.Y, Binding->Point.Z};
		}
		else if (Value.Kind == ESpatialProgramInputKind::PointSet)
		{
			if (Binding->Points.Num() > static_cast<int32>(FLimits::MaxPointSet))
			{
				return Fail(FString::Printf(TEXT("Input ID %u exceeds the point-set limit."), Expected.Id));
			}
			std::size_t Count = 0;
			for (const FVector& Point : Binding->Points)
			{
				Points[Slot][Count++] = {Point.X, Point.Y, Point.Z};
			}
			Value.Points = std::span{Points[Slot]}.first(Count);
		}
		else
		{
			Value.Scalar = Binding->Scalar;
		}
	}

	const FSpatialProgramTestProvider NoProvider;
	FProgramTestProviderAdapter Adapter(Provider ? *Provider : NoProvider);
	FSpatialProgramJob Job;
	const ESpatialStatus PrepareStatus = Job.Prepare();
	if (PrepareStatus != ESpatialStatus::Ready)
	{
		return Fail(FString::Printf(TEXT("Could not prepare the test job: %s."), ProgramStatusText(PrepareStatus)));
	}
	FSpatialProgramRequest Request;
	Request.Program = Program;
	Request.Origin = {Case.Origin.X, Case.Origin.Y, Case.Origin.Z};
	Request.Inputs = std::span{Values}.first(ProgramInputs.size());
	const ESpatialStatus BeginStatus = Job.Begin(Provider ? &Adapter : nullptr, Request);
	if (BeginStatus != ESpatialStatus::Pending)
	{
		return Fail(FString::Printf(TEXT("Could not start the test: %s."), ProgramStatusText(BeginStatus)));
	}

	// The optional fixture adapter never creates tickets, so exhausting the allowance can cancel synchronously.
	constexpr std::size_t WorkPerStage = FLimits::MaxCandidates * (FLimits::MaxPointSet + 4);
	constexpr std::size_t FixtureWorkLimit = WorkPerStage * (FLimits::MaxStages + FLimits::MaxBranches);
	FSpatialProgramResult Result;
	const ESpatialStatus Status = Job.Advance(Request.Revision, FixtureWorkLimit, Result);
	if (Status == ESpatialStatus::Pending)
	{
		Job.RequestCancel();
		(void)Job.Advance(Request.Revision, 0, Result);
		return Fail(TEXT("The test exhausted its execution allowance."));
	}
	const ESpatialStatus ExpectedStatus = Case.ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready
		? ESpatialStatus::Ready : ESpatialStatus::Empty;
	if (Status != ExpectedStatus)
	{
		return Fail(FString::Printf(TEXT("Expected %s, got %s."), ProgramStatusText(ExpectedStatus), ProgramStatusText(Status)));
	}
	if (bCheckWinner)
	{
		if (Result.Count == 0)
		{
			return Fail(TEXT("Expected a winner, but no results were published."));
		}
		const FSpatialPoint& Winner = Result.Rows[0].Point;
		const FVector Position(Winner.X, Winner.Y, Winner.Z);
		if (FVector::Dist(Position, Case.ExpectedWinner) > Case.Tolerance)
		{
			return Fail(FString::Printf(TEXT("Winner %s is outside %.6g m of %s."),
				*Position.ToString(), Case.Tolerance, *Case.ExpectedWinner.ToString()));
		}
	}
	OutReport = FString::Printf(TEXT("%s: passed (%s, %u results)."), *Label, ProgramStatusText(Status),
		static_cast<unsigned>(Result.Count));
	return true;
}

void UNexusSpatialQueryProgram::RunQueryTests()
{
	constexpr int32 MaxSavedCases = 16;
	if (TestCases.Num() > MaxSavedCases)
	{
		TestResults = FString::Printf(TEXT("Too many test cases. Keep at most %d on one asset."), MaxSavedCases);
		return;
	}
	if (TestCases.IsEmpty())
	{
		TestResults = TEXT("No saved test cases.");
		return;
	}
	TArray<FString> Reports;
	int32 Passed = 0;
	for (int32 Index = 0; Index < TestCases.Num(); ++Index)
	{
		FString& Report = Reports.AddDefaulted_GetRef();
		if (RunTestCase(Index, Report))
		{
			++Passed;
		}
	}
	TestResults = FString::Printf(TEXT("%d/%d passed.\n%s"), Passed, TestCases.Num(), *FString::Join(Reports, TEXT("\n")));
}
#endif
