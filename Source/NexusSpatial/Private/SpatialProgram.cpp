#include "Spatial/SpatialProgram.h"
#include "Spatial/SpatialQueryLimits.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace Nexus::Spatial
{
namespace
{
using FLimits = FSpatialProgramLimits;
using EOp = ESpatialProgramOp;
using EInput = ESpatialProgramInputKind;

constexpr std::uint32_t Magic = 0x5150534e; // NSPQ
constexpr std::size_t HeaderBytes = 36;
constexpr std::size_t InputBytes = 5;
constexpr std::size_t BranchBytes = 4;
constexpr std::size_t StageBytes = 43;
static_assert(HeaderBytes + FLimits::MaxInputs * InputBytes + FLimits::MaxBranches * BranchBytes
	+ FLimits::MaxStages * StageBytes <= FLimits::MaxBytes);

struct FWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;

	template <typename T>
	void Write(T Value) noexcept
	{
		std::uint64_t Remaining = Value;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Bytes[Offset++] = static_cast<std::byte>(static_cast<std::uint8_t>(Remaining));
			Remaining >>= 8;
		}
	}

	void WriteDouble(double Value) noexcept
	{
		Write(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
	}
};

struct FReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;

	template <typename T>
	T Read() noexcept
	{
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Value |= std::to_integer<std::uint64_t>(Bytes[Offset++]) << (Index * 8);
		}
		return static_cast<T>(Value);
	}

	double ReadDouble() noexcept
	{
		return std::bit_cast<double>(Read<std::uint64_t>());
	}
};

[[nodiscard]] FSpatialProgramDiagnostic Invalid(std::uint32_t StageId = 0) noexcept
{
	return {ESpatialStatus::InvalidInput, StageId};
}

[[nodiscard]] bool FitsBounds(const FSpatialProgramDefinition& Definition) noexcept
{
	return Definition.CandidateLimit > 0 && Definition.CandidateLimit <= FLimits::MaxCandidates
		&& Definition.ResultLimit > 0 && Definition.ResultLimit <= FLimits::MaxResults
		&& Definition.ResultLimit <= Definition.CandidateLimit
		&& Definition.RayLimit <= FLimits::MaxRays
		&& Definition.SearchNodeLimit > 0 && Definition.SearchNodeLimit <= FLimits::MaxSearchNodes
		&& Definition.Inputs.size() <= FLimits::MaxInputs
		&& !Definition.Branches.empty() && Definition.Branches.size() <= FLimits::MaxBranches
		&& !Definition.Stages.empty() && Definition.Stages.size() <= FLimits::MaxStages;
}

[[nodiscard]] bool HasInput(const FSpatialProgramDefinition& Definition, std::uint8_t Slot, EInput Kind) noexcept
{
	return Slot < Definition.Inputs.size() && Definition.Inputs[Slot].Kind == Kind;
}

enum class EPhase : std::uint8_t { Generate, Transform, Measure, Filter, Score };

[[nodiscard]] EPhase PhaseOf(EOp Op) noexcept
{
	switch (Op)
	{
	case EOp::GeneratePoint:
	case EOp::GeneratePointSet:
	case EOp::GenerateRing:
	case EOp::GenerateGrid:
		return EPhase::Generate;
	case EOp::Offset:
	case EOp::Deduplicate:
	case EOp::Project:
		return EPhase::Transform;
	case EOp::MeasureDistance:
	case EOp::MeasureHeight:
	case EOp::MeasurePathDistance:
	case EOp::MeasureVisibility:
	case EOp::MeasureCustom:
		return EPhase::Measure;
	case EOp::Score:
		return EPhase::Score;
	default:
		return EPhase::Filter;
	}
}

[[nodiscard]] bool CheckStageFields(const FSpatialProgramDefinition& Definition, const FSpatialProgramStage& Stage) noexcept
{
	if (Stage.Id == 0 || Stage.Op > EOp::Score || Stage.Reduction > ESpatialProgramReduction::Mean
		|| Stage.Curve > ESpatialProgramCurve::SmoothStep
		|| !std::isfinite(Stage.A) || !std::isfinite(Stage.B) || !std::isfinite(Stage.C)
		|| std::abs(Stage.A) > FSpatialQueryLimits::MaxCoordinate
		|| std::abs(Stage.B) > FSpatialQueryLimits::MaxCoordinate
		|| std::abs(Stage.C) > FSpatialQueryLimits::MaxCoordinate)
	{
		return false;
	}
	const bool bCustom = Stage.Op == EOp::MeasureCustom;
	if (bCustom ? (Stage.ExtensionId == 0 || Stage.ExtensionVersion == 0)
		: (Stage.ExtensionId != 0 || Stage.ExtensionVersion != 0))
	{
		return false;
	}
	if (Stage.Parameter != FLimits::NoSlot
		&& ((!bCustom && Stage.Op != EOp::FilterRange && Stage.Op != EOp::Score)
		|| !HasInput(Definition, Stage.Parameter, EInput::Scalar)))
	{
		return false;
	}
	const bool bPoint = HasInput(Definition, Stage.Input, EInput::Point);
	const bool bPointSet = HasInput(Definition, Stage.Input, EInput::PointSet);
	switch (Stage.Op)
	{
	case EOp::GeneratePoint:
		return bPoint;
	case EOp::GeneratePointSet:
		return bPointSet;
	case EOp::GenerateRing:
	case EOp::GenerateGrid:
		return bPoint && Stage.Count != 0 && Stage.Count <= Definition.CandidateLimit
			&& Stage.A > 0.0 && Stage.A <= FSpatialQueryLimits::MaxCoordinate / FLimits::MaxCandidates;
	case EOp::MeasureDistance:
	case EOp::MeasureHeight:
	case EOp::MeasurePathDistance:
	case EOp::MeasureVisibility:
		return bPoint || bPointSet;
	case EOp::MeasureCustom:
		return bPoint || bPointSet || Stage.Input == FLimits::NoSlot;
	case EOp::FilterRange:
		return Stage.Input == FLimits::NoSlot && Stage.A <= Stage.B;
	case EOp::Score:
		return Stage.Input == FLimits::NoSlot && Stage.A < Stage.B && Stage.C > 0.0;
	default:
		return Stage.Input == FLimits::NoSlot;
	}
}

[[nodiscard]] FSpatialProgramDiagnostic ValidateBranch(const FSpatialProgramDefinition& Definition,
	std::span<const FSpatialProgramStage> Stages) noexcept
{
	if (PhaseOf(Stages.front().Op) != EPhase::Generate)
	{
		return Invalid(Stages.front().Id);
	}

	std::array<bool, FLimits::MaxMetrics> Metrics{};
	struct FGroup
	{
		EOp Op = EOp::BeginAll;
		std::size_t Children = 0;
	};
	std::array<FGroup, FLimits::MaxFilterDepth + 1> Groups{};
	std::size_t Depth = 0;
	std::size_t MinCandidates = 0;
	EPhase Phase = EPhase::Generate;
	for (const FSpatialProgramStage& Stage : Stages)
	{
		if (!CheckStageFields(Definition, Stage))
		{
			return Invalid(Stage.Id);
		}
		const EPhase Next = PhaseOf(Stage.Op);
		if (Next < Phase || (Depth != 0 && Next != EPhase::Filter))
		{
			return Invalid(Stage.Id);
		}
		Phase = Next;
		if (Phase == EPhase::Generate)
		{
			if (Stage.Op != EOp::GeneratePointSet)
			{
				const std::size_t Count = Stage.Count;
				MinCandidates += Stage.Op == EOp::GeneratePoint ? 1
					: Stage.Op == EOp::GenerateRing ? Count : Count * Count;
			}
			if (MinCandidates > Definition.CandidateLimit)
			{
				return {ESpatialStatus::Capacity, Stage.Id};
			}
		}

		if (Phase == EPhase::Measure)
		{
			if (Stage.Metric >= Metrics.size() || Metrics[Stage.Metric])
			{
				return Invalid(Stage.Id);
			}
			Metrics[Stage.Metric] = true;
		}
		else if (Stage.Op == EOp::FilterRange || Stage.Op == EOp::Score)
		{
			if (Stage.Metric >= Metrics.size() || !Metrics[Stage.Metric])
			{
				return Invalid(Stage.Id);
			}
			if (Stage.Op == EOp::FilterRange)
			{
				++Groups[Depth].Children;
			}
		}
		else if (Stage.Metric != FLimits::NoSlot)
		{
			return Invalid(Stage.Id);
		}

		switch (Stage.Op)
		{
		case EOp::BeginAll:
		case EOp::BeginAny:
		case EOp::BeginNot:
			if (Depth == FLimits::MaxFilterDepth)
			{
				return {ESpatialStatus::Capacity, Stage.Id};
			}
			++Groups[Depth].Children;
			Groups[++Depth] = {Stage.Op, 0};
			break;
		case EOp::EndGroup:
			if (Depth == 0 || Groups[Depth].Children == 0
				|| (Groups[Depth].Op == EOp::BeginNot && Groups[Depth].Children != 1))
			{
				return Invalid(Stage.Id);
			}
			--Depth;
			break;
		default:
			break;
		}
	}
	return Depth == 0 ? FSpatialProgramDiagnostic{} : Invalid(Stages.back().Id);
}

[[nodiscard]] FSpatialProgramDiagnostic Validate(const FSpatialProgramDefinition& Definition) noexcept
{
	if (!FitsBounds(Definition) || Definition.Id == 0 || Definition.Revision == 0)
	{
		return Invalid();
	}

	for (std::size_t Index = 0; Index < Definition.Inputs.size(); ++Index)
	{
		const FSpatialProgramInputSlot& Input = Definition.Inputs[Index];
		if (Input.Id == 0 || Input.Kind > EInput::Scalar
			|| std::any_of(Definition.Inputs.begin(), Definition.Inputs.begin() + Index,
				[&Input](const FSpatialProgramInputSlot& Earlier) { return Earlier.Id == Input.Id; }))
		{
			return Invalid();
		}
	}
	for (std::size_t Index = 0; Index < Definition.Stages.size(); ++Index)
	{
		const FSpatialProgramStage& Stage = Definition.Stages[Index];
		if (std::any_of(Definition.Stages.begin(), Definition.Stages.begin() + Index,
			[&Stage](const FSpatialProgramStage& Earlier) { return Earlier.Id == Stage.Id; }))
		{
			return Invalid(Stage.Id);
		}
	}

	std::size_t Covered = 0;
	for (const FSpatialProgramBranch& Branch : Definition.Branches)
	{
		if (Branch.FirstStage != Covered || Branch.StageCount == 0 || Branch.StageCount > Definition.Stages.size() - Covered)
		{
			return Invalid();
		}
		const FSpatialProgramDiagnostic Diagnostic = ValidateBranch(Definition,
			Definition.Stages.subspan(Branch.FirstStage, Branch.StageCount));
		if (Diagnostic.Status != ESpatialStatus::Ready)
		{
			return Diagnostic;
		}
		Covered += Branch.StageCount;
	}
	return Covered == Definition.Stages.size() ? FSpatialProgramDiagnostic{} : Invalid();
}
}

struct FSpatialProgram::FStorage
{
	FSpatialProgramDefinition Definition;
	std::array<FSpatialProgramInputSlot, FLimits::MaxInputs> Inputs;
	std::array<FSpatialProgramBranch, FLimits::MaxBranches> Branches;
	std::array<FSpatialProgramStage, FLimits::MaxStages> Stages;
	std::array<std::byte, FLimits::MaxBytes> Canonical;
	std::size_t ByteCount = 0;
};

FSpatialProgram::FSpatialProgram(FConstructionToken) noexcept
{
}
FSpatialProgram::~FSpatialProgram() = default;

FSpatialProgramDefinition FSpatialProgram::GetDefinition() const noexcept
{
	return Storage->Definition;
}

std::span<const std::byte> FSpatialProgram::GetBytes() const noexcept
{
	return std::span{Storage->Canonical}.first(Storage->ByteCount);
}

FSpatialProgramDiagnostic FSpatialProgram::Cook(const FSpatialProgramDefinition& Definition, FSpatialProgramLease& Out) noexcept
{
	const FSpatialProgramDiagnostic Diagnostic = Validate(Definition);
	if (Diagnostic.Status != ESpatialStatus::Ready)
	{
		return Diagnostic;
	}

	auto Program = RuntimeSupport::TryMakeShared<FSpatialProgram>(FConstructionToken{});
	if (!Program)
	{
		return {ESpatialStatus::AllocationFailure};
	}
	Program->Storage = RuntimeSupport::TryMakeUnique<FStorage>();
	if (!Program->Storage)
	{
		return {ESpatialStatus::AllocationFailure};
	}
	FStorage& Owned = *Program->Storage;
	std::copy(Definition.Inputs.begin(), Definition.Inputs.end(), Owned.Inputs.begin());
	std::copy(Definition.Branches.begin(), Definition.Branches.end(), Owned.Branches.begin());
	std::copy(Definition.Stages.begin(), Definition.Stages.end(), Owned.Stages.begin());
	Owned.Definition = Definition;
	Owned.Definition.Inputs = std::span{Owned.Inputs}.first(Definition.Inputs.size());
	Owned.Definition.Branches = std::span{Owned.Branches}.first(Definition.Branches.size());
	Owned.Definition.Stages = std::span{Owned.Stages}.first(Definition.Stages.size());

	FWriter Writer{Owned.Canonical};
	Writer.Write(Magic);
	Writer.Write(FormatVersion);
	Writer.Write(Definition.Id);
	Writer.Write(Definition.Revision);
	Writer.Write(Definition.CandidateLimit);
	Writer.Write(Definition.ResultLimit);
	Writer.Write(Definition.RayLimit);
	Writer.Write(Definition.SearchNodeLimit);
	Writer.Write(static_cast<std::uint16_t>(Definition.Inputs.size()));
	Writer.Write(static_cast<std::uint16_t>(Definition.Branches.size()));
	Writer.Write(static_cast<std::uint16_t>(Definition.Stages.size()));
	for (const FSpatialProgramInputSlot& Input : Definition.Inputs)
	{
		Writer.Write(Input.Id);
		Writer.Write(static_cast<std::uint8_t>(Input.Kind));
	}
	for (const FSpatialProgramBranch& Branch : Definition.Branches)
	{
		Writer.Write(Branch.FirstStage);
		Writer.Write(Branch.StageCount);
	}
	for (const FSpatialProgramStage& Stage : Definition.Stages)
	{
		Writer.Write(Stage.Id);
		Writer.Write(static_cast<std::uint8_t>(Stage.Op));
		Writer.Write(Stage.Input);
		Writer.Write(Stage.Metric);
		Writer.Write(Stage.Parameter);
		Writer.Write(static_cast<std::uint8_t>(Stage.Reduction));
		Writer.Write(static_cast<std::uint8_t>(Stage.Curve));
		Writer.Write(static_cast<std::uint8_t>(Stage.bInverse));
		Writer.Write(Stage.Count);
		Writer.WriteDouble(Stage.A);
		Writer.WriteDouble(Stage.B);
		Writer.WriteDouble(Stage.C);
		Writer.Write(Stage.ExtensionId);
		Writer.Write(Stage.ExtensionVersion);
	}
	Owned.ByteCount = Writer.Offset;
	Out = std::move(Program);
	return {};
}

FSpatialProgramDiagnostic FSpatialProgram::Decode(std::span<const std::byte> Bytes, FSpatialProgramLease& Out) noexcept
{
	if (Bytes.size() < HeaderBytes || Bytes.size() > FLimits::MaxBytes)
	{
		return Invalid();
	}

	FReader Reader{Bytes};
	if (Reader.Read<std::uint32_t>() != Magic)
	{
		return Invalid();
	}
	if (Reader.Read<std::uint16_t>() != FormatVersion)
	{
		return {ESpatialStatus::UnsupportedVersion};
	}
	FSpatialProgramDefinition Definition;
	Definition.Id = Reader.Read<std::uint64_t>();
	Definition.Revision = Reader.Read<std::uint64_t>();
	Definition.CandidateLimit = Reader.Read<std::uint16_t>();
	Definition.ResultLimit = Reader.Read<std::uint16_t>();
	Definition.RayLimit = Reader.Read<std::uint16_t>();
	Definition.SearchNodeLimit = Reader.Read<std::uint16_t>();
	const std::size_t InputCount = Reader.Read<std::uint16_t>();
	const std::size_t BranchCount = Reader.Read<std::uint16_t>();
	const std::size_t StageCount = Reader.Read<std::uint16_t>();
	if (InputCount > FLimits::MaxInputs || BranchCount > FLimits::MaxBranches || StageCount > FLimits::MaxStages
		|| HeaderBytes + InputCount * InputBytes + BranchCount * BranchBytes + StageCount * StageBytes != Bytes.size())
	{
		return Invalid();
	}

	std::array<FSpatialProgramInputSlot, FLimits::MaxInputs> Inputs;
	std::array<FSpatialProgramBranch, FLimits::MaxBranches> Branches;
	std::array<FSpatialProgramStage, FLimits::MaxStages> Stages;
	Definition.Inputs = std::span{Inputs}.first(InputCount);
	Definition.Branches = std::span{Branches}.first(BranchCount);
	Definition.Stages = std::span{Stages}.first(StageCount);
	for (FSpatialProgramInputSlot& Input : std::span{Inputs}.first(InputCount))
	{
		Input.Id = Reader.Read<std::uint32_t>();
		Input.Kind = static_cast<EInput>(Reader.Read<std::uint8_t>());
	}
	for (FSpatialProgramBranch& Branch : std::span{Branches}.first(BranchCount))
	{
		Branch.FirstStage = Reader.Read<std::uint16_t>();
		Branch.StageCount = Reader.Read<std::uint16_t>();
	}
	for (FSpatialProgramStage& Stage : std::span{Stages}.first(StageCount))
	{
		Stage.Id = Reader.Read<std::uint32_t>();
		Stage.Op = static_cast<EOp>(Reader.Read<std::uint8_t>());
		Stage.Input = Reader.Read<std::uint8_t>();
		Stage.Metric = Reader.Read<std::uint8_t>();
		Stage.Parameter = Reader.Read<std::uint8_t>();
		Stage.Reduction = static_cast<ESpatialProgramReduction>(Reader.Read<std::uint8_t>());
		Stage.Curve = static_cast<ESpatialProgramCurve>(Reader.Read<std::uint8_t>());
		const std::uint8_t Inverse = Reader.Read<std::uint8_t>();
		if (Inverse > 1)
		{
			return Invalid(Stage.Id);
		}
		Stage.bInverse = Inverse != 0;
		Stage.Count = Reader.Read<std::uint16_t>();
		Stage.A = Reader.ReadDouble();
		Stage.B = Reader.ReadDouble();
		Stage.C = Reader.ReadDouble();
		Stage.ExtensionId = Reader.Read<std::uint32_t>();
		Stage.ExtensionVersion = Reader.Read<std::uint16_t>();
	}
	FSpatialProgramLease Candidate;
	const FSpatialProgramDiagnostic Diagnostic = Cook(Definition, Candidate);
	if (Diagnostic.Status != ESpatialStatus::Ready)
	{
		return Diagnostic;
	}
	if (!std::equal(Bytes.begin(), Bytes.end(), Candidate->GetBytes().begin()))
	{
		return Invalid();
	}
	Out = std::move(Candidate);
	return {};
}
}
