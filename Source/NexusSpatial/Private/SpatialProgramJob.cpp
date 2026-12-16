#include "Spatial/SpatialProgramJob.h"
#include "Spatial/SpatialQueryLimits.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace Nexus::Spatial
{
namespace
{
using Limits = FSpatialProgramLimits;
using Op = ESpatialProgramOp;
constexpr std::size_t MaxDiagnostics = Limits::MaxCandidates * Limits::MaxBranches;
constexpr std::size_t MaxContributions = Limits::MaxCandidates * Limits::MaxMetrics;
enum class ETruth : std::uint8_t { No, Yes, Unknown };

[[nodiscard]] bool Fits(FSpatialPoint Point) noexcept
{
	return Point.IsFinite() && std::abs(Point.X) <= FSpatialQueryLimits::MaxCoordinate
		&& std::abs(Point.Y) <= FSpatialQueryLimits::MaxCoordinate && std::abs(Point.Z) <= FSpatialQueryLimits::MaxCoordinate;
}

[[nodiscard]] double Distance(FSpatialPoint A, FSpatialPoint B) noexcept
{
	return std::hypot(A.X - B.X, A.Y - B.Y, A.Z - B.Z);
}

[[nodiscard]] bool IsGenerator(Op Value) noexcept { return Value <= Op::GenerateGrid; }
[[nodiscard]] bool IsTransform(Op Value) noexcept { return Value >= Op::Offset && Value <= Op::Project; }
[[nodiscard]] bool NeedsProvider(Op Value) noexcept
{
	return Value == Op::Project || Value == Op::MeasurePathDistance || Value == Op::MeasureVisibility || Value == Op::MeasureCustom;
}

struct FFilterGroup
{
	Op Kind = Op::BeginAll;
	ETruth Value = ETruth::Yes;
	std::uint32_t RejectedStage = 0;
	bool bSkip = false;

	[[nodiscard]] bool CanAccept() const noexcept
	{
		return !bSkip && (Kind != Op::BeginAll || Value != ETruth::No) && (Kind != Op::BeginAny || Value != ETruth::Yes);
	}

	void Add(ETruth Child, std::uint32_t StageId) noexcept
	{
		switch (Kind)
		{
		case Op::BeginNot:
			Value = Child == ETruth::Unknown ? ETruth::Unknown : Child == ETruth::Yes ? ETruth::No : ETruth::Yes;
			break;
		case Op::BeginAny:
			if (Child == ETruth::Yes || (Child == ETruth::Unknown && Value == ETruth::No))
			{
				Value = Child;
			}
			break;
		default:
			if (Child == ETruth::No || (Child == ETruth::Unknown && Value == ETruth::Yes))
			{
				Value = Child;
			}
			break;
		}
		if (Value != ETruth::Yes && RejectedStage == 0)
		{
			RejectedStage = StageId;
		}
	}
};

struct FReduction
{
	double Value = 0.0;
	std::size_t Count = 0;
	bool bUnavailable = false;

	void Add(double Sample, ESpatialProgramReduction Kind) noexcept
	{
		++Count;
		if (Count == 1)
		{
			Value = Sample;
			return;
		}
		switch (Kind)
		{
		case ESpatialProgramReduction::Minimum: Value = std::min(Value, Sample); break;
		case ESpatialProgramReduction::Maximum: Value = std::max(Value, Sample); break;
		case ESpatialProgramReduction::Mean: Value += (Sample / static_cast<double>(Count)) - (Value / static_cast<double>(Count)); break;
		}
	}
};
}

struct FSpatialProgramJob::FState
{
	FSpatialProgramLease Program;
	FSpatialProgramDefinition Definition;
	ISpatialProgramProvider* Provider = nullptr;
	FSpatialRevision Revision;
	FSpatialPoint Origin;
	std::array<FSpatialProgramInputValue, Limits::MaxInputs> Inputs{};
	std::array<std::array<FSpatialPoint, Limits::MaxPointSet>, Limits::MaxInputs> PointSets{};
	std::array<FSpatialProgramCandidate, Limits::MaxCandidates> Candidates{};
	std::array<std::uint32_t, Limits::MaxCandidates> Rejections{};
	std::array<std::size_t, Limits::MaxCandidates> DiagnosticSlots{};
	std::array<FSpatialProgramCandidateDiagnostic, MaxDiagnostics> Diagnostics{};
	std::array<FSpatialProgramContribution, MaxContributions> Contributions{};
	std::array<FFilterGroup, Limits::MaxFilterDepth + 1> Groups{};
	std::array<double, Limits::MaxMetrics> Metrics{};
	std::array<bool, Limits::MaxMetrics> Available{};
	std::array<bool, Limits::MaxMetrics> Measured{};
	std::array<std::size_t, Limits::MaxMetrics> MetricStages{};
	std::size_t ReturnStage = 0;
	bool bMeasuring = false;
	FReduction Reduction;
	std::size_t Branch = 0, Stage = 0, Candidate = 0, CandidateCount = 0, FirstEvaluation = 0;
	std::size_t DiagnosticCount = 0, ContributionCount = 0, FirstContribution = 0, ContextIndex = 0;
	std::size_t Depth = 0, Rays = 0, SearchNodes = 0;
	double WeightedTotal = 0.0, WeightTotal = 0.0;
	std::uint32_t NextId = 1;
	std::uint64_t Ticket = 0;
	FSpatialProgramWork PendingWork;
	ESpatialStatus StopStatus = ESpatialStatus::Pending;
	bool bActive = false, bEvaluating = false, bDiagnostics = false, bTruncated = false;

	void BeginBranch() noexcept;
	void ResetCandidate() noexcept;
	[[nodiscard]] ESpatialStatus Generate(const FSpatialProgramStage& Step) noexcept;
	[[nodiscard]] ESpatialStatus Transform(const FSpatialProgramStage& Step) noexcept;
	[[nodiscard]] ESpatialStatus Evaluate(const FSpatialProgramStage& Step) noexcept;
	[[nodiscard]] ESpatialStatus Measure(const FSpatialProgramStage& Step) noexcept;
	[[nodiscard]] ESpatialStatus Submit(const FSpatialProgramStage& Step, FSpatialPoint Context) noexcept;
	[[nodiscard]] ESpatialStatus Accept(const FSpatialProgramStage& Step, const FSpatialProgramWorkResult& Work) noexcept;
	[[nodiscard]] ESpatialStatus PublishBranch(FSpatialProgramResult& Out) noexcept;
	[[nodiscard]] ESpatialStatus Step(FSpatialProgramResult& Out) noexcept;
	void RecordCandidate() noexcept;
	[[nodiscard]] ESpatialStatus Finish(ESpatialStatus Status) noexcept;

	[[nodiscard]] double Parameter(const FSpatialProgramStage& Step) const noexcept
	{
		return Step.Parameter == Limits::NoSlot ? 0.0 : Inputs[Step.Parameter].Scalar;
	}
};

void FSpatialProgramJob::FState::BeginBranch() noexcept
{
	const auto Stages = Definition.Branches[Branch];
	Stage = Stages.FirstStage;
	FirstEvaluation = Stage;
	const std::size_t End = Stage + Stages.StageCount;
	while (FirstEvaluation < End &&
		(IsGenerator(Definition.Stages[FirstEvaluation].Op) || IsTransform(Definition.Stages[FirstEvaluation].Op)))
	{
		++FirstEvaluation;
	}
	for (std::size_t Index = FirstEvaluation; Index < End; ++Index)
	{
		const auto& Metric = Definition.Stages[Index];
		if (Metric.Op >= Op::MeasureDistance && Metric.Op <= Op::MeasureCustom)
		{
			MetricStages[Metric.Metric] = Index;
		}
	}
	Candidate = 0;
	CandidateCount = 0;
	bEvaluating = false;
}

void FSpatialProgramJob::FState::ResetCandidate() noexcept
{
	Stage = FirstEvaluation;
	ContextIndex = 0;
	Reduction = {};
	Groups[0] = {};
	Available.fill(false);
	Measured.fill(false);
	bMeasuring = false;
	Depth = 0;
	WeightedTotal = 0.0;
	WeightTotal = 0.0;
	FirstContribution = ContributionCount;
	bTruncated = false;
}

ESpatialStatus FSpatialProgramJob::FState::Generate(const FSpatialProgramStage& Step) noexcept
{
	const auto& Input = Inputs[Step.Input];
	std::size_t Count = 1;
	switch (Step.Op)
	{
	case Op::GeneratePointSet: Count = Input.Points.size(); break;
	case Op::GenerateRing: Count = Step.Count; break;
	case Op::GenerateGrid: Count = std::size_t{Step.Count} * Step.Count; break;
	default: break;
	}
	if (Count > Definition.CandidateLimit - CandidateCount)
	{
		return ESpatialStatus::Capacity;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		FSpatialPoint Point = Input.Point;
		switch (Step.Op)
		{
		case Op::GeneratePointSet:
			Point = Input.Points[Index];
			break;
		case Op::GenerateRing:
		{
			const double Angle = 2.0 * std::numbers::pi_v<double> * static_cast<double>(Index) / Step.Count;
			Point.X += Step.A * std::cos(Angle);
			Point.Y += Step.A * std::sin(Angle);
			break;
		}
		case Op::GenerateGrid:
		{
			const double Centre = (Step.Count - 1) * 0.5;
			Point.X += (static_cast<double>(Index % Step.Count) - Centre) * Step.A;
			Point.Y += (static_cast<double>(Index / Step.Count) - Centre) * Step.A;
			break;
		}
		default: break;
		}
		if (!Fits(Point))
		{
			return ESpatialStatus::InvalidInput;
		}
		Candidates[CandidateCount] = {NextId++, Step.Id, Point, 0.0};
		Rejections[CandidateCount++] = 0;
	}
	++Stage;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialProgramJob::FState::Transform(const FSpatialProgramStage& Step) noexcept
{
	if (Candidate == CandidateCount)
	{
		Candidate = 0;
		++Stage;
		return ESpatialStatus::Pending;
	}
	if (Rejections[Candidate] != 0)
	{
		++Candidate;
		return ESpatialStatus::Pending;
	}
	auto& Point = Candidates[Candidate].Point;
	switch (Step.Op)
	{
	case Op::Offset:
		Point = {Point.X + Step.A, Point.Y + Step.B, Point.Z + Step.C};
		if (!Fits(Point))
		{
			return ESpatialStatus::InvalidInput;
		}
		break;
	case Op::Deduplicate:
		for (std::size_t Previous = 0; Previous < Candidate; ++Previous)
		{
			if (Rejections[Previous] == 0 && Distance(Point, Candidates[Previous].Point) <= Step.A)
			{
				Rejections[Candidate] = Step.Id;
				break;
			}
		}
		break;
	case Op::Project:
		return Submit(Step, Point);
	default:
		return ESpatialStatus::InvalidInput;
	}
	++Candidate;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialProgramJob::FState::Submit(const FSpatialProgramStage& Step, FSpatialPoint Context) noexcept
{
	std::size_t SearchQuota = 0;
	if (Step.Op == Op::MeasurePathDistance)
	{
		if (SearchNodes >= Definition.SearchNodeLimit)
		{
			return ESpatialStatus::SearchBudgetExhausted;
		}
		std::size_t Remaining = 1;
		for (std::size_t Index = Stage; Index < Definition.Branches[Branch].FirstStage + Definition.Branches[Branch].StageCount; ++Index)
		{
			const auto& Other = Definition.Stages[Index];
			if (Other.Op == Op::MeasurePathDistance)
			{
				const auto& Input = Inputs[Other.Input];
				const std::size_t Count = Input.Kind == ESpatialProgramInputKind::PointSet ? Input.Points.size() : 1;
				Remaining += Count * (CandidateCount - Candidate) - (Index == Stage ? ContextIndex + 1 : 0);
			}
		}
		SearchQuota = std::max<std::size_t>(1, (Definition.SearchNodeLimit - SearchNodes) / Remaining);
	}
	if (Step.Op == Op::MeasureVisibility && Rays == Definition.RayLimit)
	{
		return ESpatialStatus::RayBudgetExhausted;
	}
	PendingWork = {Step.Op, Revision, Origin, Candidates[Candidate].Point, Context, Step.A + Parameter(Step),
		Step.B, Step.C, Step.ExtensionId, Step.ExtensionVersion, static_cast<std::uint16_t>(SearchQuota)};
	FSpatialProgramWorkResult Work;
	std::uint64_t NewTicket = 0;
	const ESpatialStatus Status = Provider->Begin(PendingWork, NewTicket, Work);
	if (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Pending)
	{
		if (Step.Op == Op::MeasureVisibility)
		{
			++Rays;
		}
	}
	if (Status == ESpatialStatus::Pending)
	{
		Ticket = NewTicket;
		return NewTicket != 0 ? ESpatialStatus::Pending : ESpatialStatus::Failed;
	}
	return Status == ESpatialStatus::Ready ? Accept(Step, Work)
		: Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Status;
}

ESpatialStatus FSpatialProgramJob::FState::Accept(const FSpatialProgramStage& Step, const FSpatialProgramWorkResult& Work) noexcept
{
	if (Work.SearchNodesUsed > PendingWork.SearchNodeLimit)
	{
		return ESpatialStatus::SearchBudgetExhausted;
	}
	SearchNodes += Work.SearchNodesUsed;
	if (Step.Op == Op::Project)
	{
		if (!Work.bAvailable)
		{
			Rejections[Candidate] = Step.Id;
		}
		else if (!Fits(Work.Point))
		{
			return ESpatialStatus::Failed;
		}
		else
		{
			Candidates[Candidate].Point = Work.Point;
		}
		++Candidate;
		return ESpatialStatus::Pending;
	}
	if (Work.bAvailable)
	{
		if (!std::isfinite(Work.Value))
		{
			return ESpatialStatus::Failed;
		}
		Reduction.Add(Work.Value, Step.Reduction);
	}
	else
	{
		Reduction.bUnavailable = true;
	}
	++ContextIndex;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialProgramJob::FState::Measure(const FSpatialProgramStage& Step) noexcept
{
	const auto* Input = Step.Input == Limits::NoSlot ? nullptr : &Inputs[Step.Input];
	const bool bMultiple = Input && Input->Kind == ESpatialProgramInputKind::PointSet;
	const std::size_t Count = bMultiple ? Input->Points.size() : 1;
	if (ContextIndex == Count)
	{
		Available[Step.Metric] = Reduction.Count != 0 && !Reduction.bUnavailable;
		Metrics[Step.Metric] = Reduction.Value;
		Measured[Step.Metric] = true;
		Reduction = {};
		ContextIndex = 0;
		Stage = ReturnStage;
		bMeasuring = false;
		return ESpatialStatus::Pending;
	}
	const FSpatialPoint Context = bMultiple ? Input->Points[ContextIndex] : Input ? Input->Point : Origin;
	if (NeedsProvider(Step.Op))
	{
		return Submit(Step, Context);
	}
	const auto Point = Candidates[Candidate].Point;
	Reduction.Add(Step.Op == Op::MeasureDistance ? Distance(Point, Context) : Point.Z - Context.Z, Step.Reduction);
	++ContextIndex;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialProgramJob::FState::Evaluate(const FSpatialProgramStage& Step) noexcept
{
	switch (Step.Op)
	{
	case Op::BeginAll:
	case Op::BeginAny:
	case Op::BeginNot:
	{
		const bool bSkip = !Groups[Depth].CanAccept();
		Groups[++Depth] = {Step.Op, Step.Op == Op::BeginAll ? ETruth::Yes : ETruth::No, 0, bSkip};
		break;
	}
	case Op::EndGroup:
	{
		const FFilterGroup Group = Groups[Depth--];
		if (!Group.bSkip)
		{
			Groups[Depth].Add(Group.Value, Group.RejectedStage == 0 ? Step.Id : Group.RejectedStage);
		}
		break;
	}
	case Op::FilterRange:
	{
		const double Low = Step.A + Parameter(Step);
		if (!std::isfinite(Low) || Low > Step.B)
		{
			return ESpatialStatus::InvalidInput;
		}
		const double Value = Metrics[Step.Metric];
		Groups[Depth].Add(!Available[Step.Metric] ? ETruth::Unknown
			: Value >= Low && Value <= Step.B ? ETruth::Yes : ETruth::No, Step.Id);
		break;
	}
	case Op::Score:
	{
		if (Groups[0].Value != ETruth::Yes)
		{
			Rejections[Candidate] = Groups[0].RejectedStage;
			break;
		}
		if (!Available[Step.Metric])
		{
			Rejections[Candidate] = Step.Id;
			break;
		}
		const double Low = Step.A + Parameter(Step);
		const double Range = Step.B - Low;
		if (!(Range > 0.0) || !std::isfinite(Range))
		{
			return ESpatialStatus::InvalidInput;
		}
		const double Raw = Metrics[Step.Metric];
		double Value = std::clamp((Raw - Low) / Range, 0.0, 1.0);
		if (Step.bInverse)
		{
			Value = 1.0 - Value;
		}
		switch (Step.Curve)
		{
		case ESpatialProgramCurve::Square: Value *= Value; break;
		case ESpatialProgramCurve::SmoothStep: Value *= Value * (3.0 - 2.0 * Value); break;
		default: break;
		}
		WeightedTotal += Value * Step.C;
		WeightTotal += Step.C;
		if (!std::isfinite(WeightedTotal) || !std::isfinite(WeightTotal))
		{
			return ESpatialStatus::InvalidInput;
		}
		if (bDiagnostics)
		{
			if (ContributionCount < Contributions.size())
			{
				Contributions[ContributionCount++] = {Step.Id, Raw, Value, Value * Step.C};
			}
			else
			{
				bTruncated = true;
			}
		}
		break;
	}
	default:
		break;
	}
	++Stage;
	return ESpatialStatus::Pending;
}

void FSpatialProgramJob::FState::RecordCandidate() noexcept
{
	if (!Rejections[Candidate] && Groups[0].Value != ETruth::Yes)
	{
		Rejections[Candidate] = Groups[0].RejectedStage;
	}
	Candidates[Candidate].Score = WeightTotal > 0.0 ? WeightedTotal / WeightTotal : 0.0;
	if (bDiagnostics)
	{
		DiagnosticSlots[Candidate] = DiagnosticCount;
		Diagnostics[DiagnosticCount++] = {Candidates[Candidate], Rejections[Candidate],
			static_cast<std::uint16_t>(Branch), false,
			std::span<const FSpatialProgramContribution>{Contributions}.subspan(FirstContribution, ContributionCount - FirstContribution), bTruncated};
	}
}

ESpatialStatus FSpatialProgramJob::FState::PublishBranch(FSpatialProgramResult& Out) noexcept
{
	std::array<std::size_t, Limits::MaxCandidates> Ranked{};
	std::size_t RankCount = 0;
	for (std::size_t Index = 0; Index < CandidateCount; ++Index)
	{
		if (!Rejections[Index])
		{
			Ranked[RankCount++] = Index;
		}
	}
	if (RankCount == 0)
	{
		if (++Branch < Definition.Branches.size())
		{
			BeginBranch();
			return ESpatialStatus::Pending;
		}
		return ESpatialStatus::Empty;
	}
	std::sort(Ranked.begin(), Ranked.begin() + RankCount, [this](std::size_t Left, std::size_t Right)
	{
		const auto& A = Candidates[Left];
		const auto& B = Candidates[Right];
		return A.Score != B.Score ? A.Score > B.Score : A.Id < B.Id;
	});
	FSpatialProgramResult Result;
	Result.DefinitionId = Definition.Id;
	Result.DefinitionRevision = Definition.Revision;
	Result.Branch = static_cast<std::uint16_t>(Branch);
	Result.Count = static_cast<std::uint16_t>(std::min<std::size_t>(RankCount, Definition.ResultLimit));
	for (std::size_t Row = 0; Row < Result.Count; ++Row)
	{
		Result.Rows[Row] = Candidates[Ranked[Row]];
		if (bDiagnostics)
		{
			Diagnostics[DiagnosticSlots[Ranked[Row]]].bSelected = true;
		}
	}
	Out = Result;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialProgramJob::FState::Step(FSpatialProgramResult& Out) noexcept
{
	if (!bEvaluating)
	{
		if (Stage < FirstEvaluation)
		{
			const auto& Current = Definition.Stages[Stage];
			return IsGenerator(Current.Op) ? Generate(Current) : Transform(Current);
		}
		Candidate = 0;
		bEvaluating = true;
		ResetCandidate();
	}
	if (Candidate == CandidateCount)
	{
		return PublishBranch(Out);
	}
	if (Stage == Definition.Branches[Branch].FirstStage + Definition.Branches[Branch].StageCount || Rejections[Candidate])
	{
		RecordCandidate();
		++Candidate;
		ResetCandidate();
		return ESpatialStatus::Pending;
	}
	if (bMeasuring)
	{
		return Measure(Definition.Stages[Stage]);
	}
	const auto& Current = Definition.Stages[Stage];
	if (Current.Op == Op::FilterRange && !Groups[Depth].CanAccept())
	{
		++Stage;
		return ESpatialStatus::Pending;
	}
	if ((Current.Op == Op::FilterRange || (Current.Op == Op::Score && Groups[0].Value == ETruth::Yes))
		&& !Measured[Current.Metric])
	{
		ReturnStage = Stage;
		Stage = MetricStages[Current.Metric];
		bMeasuring = true;
		return Measure(Definition.Stages[Stage]);
	}
	return Evaluate(Current);
}

ESpatialStatus FSpatialProgramJob::FState::Finish(ESpatialStatus Status) noexcept
{
	bActive = false;
	Program = {};
	Definition = {};
	Provider = nullptr;
	return Status;
}

FSpatialProgramJob::FSpatialProgramJob() noexcept = default;
FSpatialProgramJob::~FSpatialProgramJob() = default;

ESpatialStatus FSpatialProgramJob::Prepare() noexcept
{
	if (State)
	{
		return State->bActive ? ESpatialStatus::Busy : ESpatialStatus::Ready;
	}
	State = RuntimeSupport::TryMakeUnique<FState>();
	return State ? ESpatialStatus::Ready : ESpatialStatus::AllocationFailure;
}

ESpatialStatus FSpatialProgramJob::Begin(ISpatialProgramProvider* Provider, const FSpatialProgramRequest& Request) noexcept
{
	if (!State)
	{
		return ESpatialStatus::Unavailable;
	}
	if (State->bActive)
	{
		return ESpatialStatus::Busy;
	}
	if (!Request.Program || !Fits(Request.Origin))
	{
		return ESpatialStatus::InvalidInput;
	}
	const FSpatialProgramDefinition Definition = Request.Program->GetDefinition();
	if (Definition.Branches.empty() || Definition.Inputs.size() != Request.Inputs.size())
	{
		return ESpatialStatus::InvalidInput;
	}
	for (std::size_t Index = 0; Index < Request.Inputs.size(); ++Index)
	{
		const auto& Input = Request.Inputs[Index];
		if (Input.Id != Definition.Inputs[Index].Id || Input.Kind != Definition.Inputs[Index].Kind)
		{
			return ESpatialStatus::InvalidInput;
		}
		switch (Input.Kind)
		{
		case ESpatialProgramInputKind::Point:
			if (!Fits(Input.Point))
			{
				return ESpatialStatus::InvalidInput;
			}
			break;
		case ESpatialProgramInputKind::PointSet:
			if (Input.Points.size() > Limits::MaxPointSet || !std::ranges::all_of(Input.Points, Fits))
			{
				return ESpatialStatus::InvalidInput;
			}
			break;
		case ESpatialProgramInputKind::Scalar:
			if (!std::isfinite(Input.Scalar))
			{
				return ESpatialStatus::InvalidInput;
			}
			break;
		}
	}
	for (const auto& Step : Definition.Stages)
	{
		if (NeedsProvider(Step.Op) && (!Provider || !Provider->Supports(Step.Op, Step.ExtensionId, Step.ExtensionVersion)))
		{
			return ESpatialStatus::Unavailable;
		}
	}
	for (std::size_t Index = 0; Index < Request.Inputs.size(); ++Index)
	{
		const auto& Input = Request.Inputs[Index];
		State->Inputs[Index] = Input;
		State->Inputs[Index].Points = {};
		if (Input.Kind == ESpatialProgramInputKind::PointSet)
		{
			std::ranges::copy(Input.Points, State->PointSets[Index].begin());
			State->Inputs[Index].Points = std::span{State->PointSets[Index]}.first(Input.Points.size());
		}
	}
	State->Provider = Provider;
	State->Program = Request.Program;
	State->Definition = Definition;
	State->Revision = Request.Revision;
	State->Origin = Request.Origin;
	State->bDiagnostics = Request.bCollectDiagnostics;
	State->DiagnosticCount = 0;
	State->ContributionCount = 0;
	State->Branch = 0;
	State->NextId = 1;
	State->Rays = 0;
	State->SearchNodes = 0;
	State->StopStatus = ESpatialStatus::Pending;
	State->bActive = true;
	State->BeginBranch();
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialProgramJob::Advance(const FSpatialRevision& Current, std::size_t WorkQuota, FSpatialProgramResult& Out) noexcept
{
	if (!State || !State->bActive)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Current != State->Revision && State->StopStatus == ESpatialStatus::Pending)
	{
		RequestCancel();
		State->StopStatus = ESpatialStatus::StaleRevision;
	}
	if (State->Ticket)
	{
		FSpatialProgramWorkResult Work;
		const ESpatialStatus Status = State->Provider->Poll(State->Ticket, Work);
		if (Status == ESpatialStatus::Pending || Status == ESpatialStatus::Capacity)
		{
			return ESpatialStatus::Pending;
		}
		State->Ticket = 0;
		if (State->StopStatus == ESpatialStatus::Pending)
		{
			const auto Result = Status == ESpatialStatus::Ready ? State->Accept(State->Definition.Stages[State->Stage], Work)
				: Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Status;
			return Result == ESpatialStatus::Pending ? Result : State->Finish(Result);
		}
	}
	if (State->StopStatus != ESpatialStatus::Pending)
	{
		return State->Finish(State->StopStatus);
	}
	while (WorkQuota != 0)
	{
		--WorkQuota;
		const ESpatialStatus Status = State->Step(Out);
		if (Status != ESpatialStatus::Pending)
		{
			return State->Finish(Status);
		}
		if (State->Ticket)
		{
			break;
		}
	}
	return ESpatialStatus::Pending;
}

void FSpatialProgramJob::RequestCancel() noexcept
{
	if (State && State->bActive && State->StopStatus == ESpatialStatus::Pending)
	{
		State->StopStatus = ESpatialStatus::Cancelled;
		if (State->Ticket)
		{
			State->Provider->RequestCancel(State->Ticket);
		}
	}
}

std::span<const FSpatialProgramCandidateDiagnostic> FSpatialProgramJob::GetDiagnostics() const noexcept
{
	return State ? std::span<const FSpatialProgramCandidateDiagnostic>{State->Diagnostics}.first(State->DiagnosticCount)
		: std::span<const FSpatialProgramCandidateDiagnostic>{};
}
}
