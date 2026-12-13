#include "AIRuntime/RuntimePlanningProgram.h"
#include "RuntimePlanningProgramCodec.h"
#include <algorithm>
#include <limits>
namespace Nexus::AIRuntime
{
namespace RuntimePlanningPreparation
{
bool ValidLimits(const FRuntimePlanningProgramLimits& L) noexcept
{
	return L.MaxGoapActions <= 64 && L.MaxHtnPrimitives <= 64 && L.MaxHtnCompounds <= 64 && L.MaxHtnMethods <= 128 && L.MaxHtnSubtasks <= 256 && L.MaxFactBindings <= 64 &&
		L.MaxCanonicalBytes && L.MaxCanonicalBytes <= 256 * 1024 && L.MaxPreparedBytes && L.MaxPreparedBytes <= 256 * 1024 && L.MaxColdPeakBytes && L.MaxColdPeakBytes <= 1024 * 1024;
}
std::size_t CanonicalBytes(const FRuntimePlanningProgramInput& I, std::size_t Conditions) noexcept
{
	using namespace RuntimePlanningCanonical;
	return HeaderBytes + I.GoapActions.size() * GoapBytes + I.Htn.Primitives.size() * PrimitiveBytes + I.Htn.Compounds.size() * CompoundBytes + I.Htn.Methods.size() * MethodBytes + I.Htn.Subtasks.size() * TaskBytes + I.FactBindings.size() * BindingBytes + Conditions;
}
std::uint64_t References(const FRuntimePlanningProgramInput& I) noexcept
{
	std::uint64_t R = 0;
	for (const auto& A : I.GoapActions) { R |= A.Precondition.RequiredTrue | A.Precondition.RequiredFalse | A.Effect.SetMask | A.Effect.ClearMask; }
	for (const auto& A : I.Htn.Primitives) { R |= A.Condition.RequiredTrue | A.Condition.RequiredFalse | A.Effects.SetMask | A.Effects.ClearMask; }
	for (const auto& A : I.Htn.Methods) { R |= A.Condition.RequiredTrue | A.Condition.RequiredFalse; }
	return R;
}
bool InputAlias(const FRuntimePlanningProgramInput& I, const void* P, std::size_t N) noexcept
{
	using RuntimePlanningCanonical::Overlap;
	return Overlap(P, N, &I, sizeof(I)) || Overlap(P, N, I.GoapActions.data(), I.GoapActions.size_bytes()) ||
		Overlap(P, N, I.Htn.Primitives.data(), I.Htn.Primitives.size_bytes()) || Overlap(P, N, I.Htn.Compounds.data(), I.Htn.Compounds.size_bytes()) ||
		Overlap(P, N, I.Htn.Methods.data(), I.Htn.Methods.size_bytes()) || Overlap(P, N, I.Htn.Subtasks.data(), I.Htn.Subtasks.size_bytes()) || Overlap(P, N, I.FactBindings.data(), I.FactBindings.size_bytes()) ||
		(I.Conditions && Overlap(P, N, I.Conditions->GetCanonicalBytes().data(), I.Conditions->GetCanonicalBytes().size()));
}
std::size_t BaseBytes(const FRuntimePlanningProgramInput& I, std::size_t Conditions) noexcept
{
	return RuntimeSupport::SharedAllocationSize<FRuntimePlanningProgram>() + sizeof(FRuntimePlanningProgramData) +
		CanonicalBytes(I, Conditions) + I.FactBindings.size() * sizeof(FRuntimePlanningFactBinding);
}
GOAP::FGoapPreparationLimits GoapLimits(const FRuntimePlanningProgramLimits& L, std::size_t Base) noexcept
{
	GOAP::FGoapPreparationLimits D;
	D.MaxActions = L.MaxGoapActions;
	D.MaxPreparedBytes = L.MaxPreparedBytes - Base + sizeof(GOAP::FGoapActionSet);
	D.MaxColdPeakBytes = (std::max)(std::size_t{1}, L.MaxColdPeakBytes - Base);
	return D;
}
HTN::FHtnPreparationLimits HtnLimits(const FRuntimePlanningProgramLimits& L, std::size_t Base) noexcept
{
	return {L.MaxPreparedBytes - Base + sizeof(HTN::FHtnDomain), (std::max)(std::size_t{1}, L.MaxColdPeakBytes - Base), true};
}
FRuntimePlanningProgramDiagnostic Measure(const FRuntimePlanningProgramInput& I, const FRuntimePlanningProgramLimits& L, std::size_t ConditionBytes, bool CheckSchema, FRuntimePlanningProgramCapacity& Out) noexcept
{
	if (!ValidLimits(L)) { return {EPlanningProgramStatus::InvalidConfiguration}; }
	if (!I.Key.Id || !I.Key.Revision || I.Kind > EPlanningProgramKind::Htn || I.GoapActions.size() > L.MaxGoapActions || I.Htn.Primitives.size() > L.MaxHtnPrimitives ||
		I.Htn.Compounds.size() > L.MaxHtnCompounds || I.Htn.Methods.size() > L.MaxHtnMethods || I.Htn.Subtasks.size() > L.MaxHtnSubtasks || I.FactBindings.size() > L.MaxFactBindings) { return {EPlanningProgramStatus::InvalidInput}; }
	if ((I.Kind == EPlanningProgramKind::Goap && (!I.Htn.Primitives.empty() || !I.Htn.Compounds.empty() || !I.Htn.Methods.empty() || !I.Htn.Subtasks.empty() || I.Htn.AllowedFacts)) ||
		(I.Kind == EPlanningProgramKind::Htn && (!I.GoapActions.empty() || I.Htn.AllowedFacts != I.AllowedFacts)) || (I.FactBindings.empty() != (ConditionBytes == 0))) { return {EPlanningProgramStatus::InvalidInput}; }
	if (ConditionBytes > 128 * 1024) { return {EPlanningProgramStatus::CapacityExceeded}; }
	std::uint64_t Mask = 0;
	for (std::size_t X = 0; X < I.FactBindings.size(); ++X)
	{
		const auto& B = I.FactBindings[X];
		constexpr auto MaxField = (std::numeric_limits<Blackboard::FBlackboardKeyId>::max)();
		if (B.Role > EPlanningBoardRole::Squad || B.FactBit > 63 || B.FieldId > MaxField ||
			(B.ValidityFieldId != PlanningNoValidityField && B.ValidityFieldId > MaxField) || (Mask & (std::uint64_t{1} << B.FactBit)))
		{
			return {EPlanningProgramStatus::InvalidInput, static_cast<std::uint32_t>(X)};
		}
		Mask |= std::uint64_t{1} << B.FactBit;
		for (std::size_t Y = 0; Y < X; ++Y) { if (I.FactBindings[Y].Role == B.Role && I.FactBindings[Y].FieldId == B.FieldId) { return {EPlanningProgramStatus::InvalidInput, static_cast<std::uint32_t>(X)}; } }
		if (CheckSchema)
		{
			if (!I.Conditions) { return {EPlanningProgramStatus::InvalidInput}; }
			const auto& Layout = B.Role == EPlanningBoardRole::Agent ? I.Conditions->GetAgentLayout() : I.Conditions->GetSquadLayout();
			const auto* Value = Layout.GetKey(static_cast<Blackboard::FBlackboardKeyId>(B.FieldId));
			const auto* Validity = B.ValidityFieldId == PlanningNoValidityField ? nullptr : Layout.GetKey(static_cast<Blackboard::FBlackboardKeyId>(B.ValidityFieldId));
			if (Layout.GetHash() != B.LayoutHash || !Value || Value->Type != Blackboard::EBlackboardValueType::Bool ||
				(B.ValidityFieldId != UINT32_MAX && (!Validity || Validity->Type != Blackboard::EBlackboardValueType::Bool))) { return {EPlanningProgramStatus::InvalidInput, static_cast<std::uint32_t>(X)}; }
		}
	}
	if (!I.FactBindings.empty() && Mask != I.AllowedFacts) { return {EPlanningProgramStatus::InvalidInput}; }
	const auto Canonical = CanonicalBytes(I, ConditionBytes); if (Canonical > L.MaxCanonicalBytes) { return {EPlanningProgramStatus::CapacityExceeded}; }
	const auto Base = BaseBytes(I, ConditionBytes);
	if (Base > L.MaxPreparedBytes || Base > L.MaxColdPeakBytes) { return {EPlanningProgramStatus::CapacityExceeded}; }
	std::size_t DomainReserved = 0, DomainPeak = 0, DomainScratch = 0, Allocations = 0;
	if (I.Kind == EPlanningProgramKind::Goap)
	{
		GOAP::FGoapPreparationCapacity C; const auto D = GOAP::FGoapActionSet::MeasurePreparation(I.AllowedFacts, I.GoapActions, GoapLimits(L, Base), C);
		if (D.Status != GOAP::EGoapPreparationStatus::Ready) { return {D.Status == GOAP::EGoapPreparationStatus::CapacityExceeded ? EPlanningProgramStatus::CapacityExceeded : EPlanningProgramStatus::DomainFailure}; }
		DomainReserved = C.ReservedBytes - sizeof(GOAP::FGoapActionSet); DomainPeak = C.ColdPeakBytes; DomainScratch = C.ColdScratchBytes; Allocations = C.AllocationCount;
	}
	else
	{
		HTN::FHtnPreparationCapacity C; const auto D = HTN::FHtnDomain::MeasurePreparation(I.Htn, HtnLimits(L, Base), C);
		if (D.Error != HTN::EHtnValidationError::None) { return {D.Error == HTN::EHtnValidationError::CapacityExceeded ? EPlanningProgramStatus::CapacityExceeded : EPlanningProgramStatus::DomainFailure}; }
		DomainReserved = C.ReservedBytes - sizeof(HTN::FHtnDomain); DomainPeak = C.ColdPeakBytes; DomainScratch = C.ColdScratchBytes; Allocations = C.AllocationCount;
	}
	const auto Reserved = Base + DomainReserved, Peak = Base + DomainPeak;
	if (Reserved > L.MaxPreparedBytes || Peak > L.MaxColdPeakBytes || Reserved > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())) { return {EPlanningProgramStatus::CapacityExceeded}; }
	Out = {Reserved, Canonical, DomainScratch, Peak, 3 + std::size_t(!I.FactBindings.empty()) + Allocations}; return {};
}
FRuntimePlanningProgramDiagnostic MeasureConditions(std::span<const std::byte> Bytes, ConditionVM::FConditionBundleCapacity& Conditions) noexcept
{
	if (Bytes.empty()) { return {}; }
	// One fixed nested recipe keeps input preparation and canonical replay equally admissible.
	const auto Status = ConditionVM::FConditionBundle::MeasureCanonical(Bytes, {}, Conditions).Status;
	if (Status == ConditionVM::EConditionBundleStatus::Ready) { return {}; }
	return {Status == ConditionVM::EConditionBundleStatus::CapacityExceeded ? EPlanningProgramStatus::CapacityExceeded : EPlanningProgramStatus::InvalidInput};
}
FRuntimePlanningProgramDiagnostic DecodeLimits(std::span<const std::byte> Bytes, const FRuntimePlanningProgramLimits& Limits,
	FRuntimePlanningProgramLimits& Construction, ConditionVM::FConditionBundleCapacity& Conditions) noexcept
{
	Construction = Limits;
	if (Bytes.empty()) { return {}; }
	const auto Diagnostic = MeasureConditions(Bytes, Conditions);
	if (Diagnostic.Status != EPlanningProgramStatus::Ready)
	{
		return {Diagnostic.Status == EPlanningProgramStatus::InvalidInput ? EPlanningProgramStatus::CorruptData : Diagnostic.Status};
	}
	if (Conditions.ColdPeakBytes > Limits.MaxColdPeakBytes || Conditions.ReservedBytes >= Limits.MaxColdPeakBytes)
	{
		return {EPlanningProgramStatus::CapacityExceeded};
	}
	Construction.MaxColdPeakBytes -= Conditions.ReservedBytes;
	return {};
}
}
FRuntimePlanningProgram::FRuntimePlanningProgram(FConstructionToken) noexcept {}
FRuntimePlanningProgram::~FRuntimePlanningProgram() noexcept = default;
FRuntimePlanningProgramDiagnostic FRuntimePlanningProgram::Measure(const FRuntimePlanningProgramInput& I, const FRuntimePlanningProgramLimits& L, FRuntimePlanningProgramCapacity& Out) noexcept
{
	FRuntimePlanningProgramCapacity Candidate;
	const auto Diagnostic = RuntimePlanningPreparation::Measure(I, L, I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0, true, Candidate);
	if (Diagnostic.Status != EPlanningProgramStatus::Ready) { return Diagnostic; }
	ConditionVM::FConditionBundleCapacity Conditions;
	const auto Schema = RuntimePlanningPreparation::MeasureConditions(I.Conditions ? I.Conditions->GetCanonicalBytes() : std::span<const std::byte>{}, Conditions);
	if (Schema.Status != EPlanningProgramStatus::Ready) { return Schema; }
	if (RuntimePlanningPreparation::InputAlias(I, &Out, sizeof(Out)) || RuntimePlanningCanonical::Overlap(&L, sizeof(L), &Out, sizeof(Out))) { return {EPlanningProgramStatus::InvalidInput}; }
	Out = Candidate; return {};
}
FRuntimePlanningProgramDiagnostic FRuntimePlanningProgram::Prepare(const FRuntimePlanningProgramInput& I, const FRuntimePlanningProgramLimits& L, FRuntimePlanningProgramLease& Out) noexcept
{
	FRuntimePlanningProgramCapacity C; const auto D = Measure(I, L, C); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	if (RuntimePlanningPreparation::InputAlias(I, &Out, sizeof(Out))) { return {EPlanningProgramStatus::InvalidInput}; }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimePlanningProgram>(FConstructionToken{});
	if (!Candidate) { return {EPlanningProgramStatus::AllocationFailure}; }
	Candidate->Data = RuntimeSupport::TryMakeUnique<FRuntimePlanningProgramData>(); if (!Candidate->Data) { return {EPlanningProgramStatus::AllocationFailure}; }
	auto& P = *Candidate->Data;
	const auto Base = RuntimePlanningPreparation::BaseBytes(I, I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0);
	if (!P.Canonical.TryResize(C.CanonicalBytes) || !P.Bindings.TryResize(I.FactBindings.size())) { return {EPlanningProgramStatus::AllocationFailure}; }
	if (I.Kind == EPlanningProgramKind::Goap)
	{
		const auto Status = P.Goap.Prepare(I.AllowedFacts, I.GoapActions, RuntimePlanningPreparation::GoapLimits(L, Base));
		if (Status.Status != GOAP::EGoapPreparationStatus::Ready) { return {Status.Status == GOAP::EGoapPreparationStatus::AllocationFailure ? EPlanningProgramStatus::AllocationFailure : EPlanningProgramStatus::DomainFailure}; }
	}
	else
	{
		const auto Status = P.Htn.Prepare(I.Htn, RuntimePlanningPreparation::HtnLimits(L, Base));
		if (Status.Error != HTN::EHtnValidationError::None) { return {Status.Error == HTN::EHtnValidationError::AllocationFailure ? EPlanningProgramStatus::AllocationFailure : EPlanningProgramStatus::DomainFailure}; }
	}
	P.Key = I.Key; P.Kind = I.Kind; P.ConditionKey = I.Conditions ? I.Conditions->GetKey() : ConditionVM::FConditionBundleKey{};
	P.ConditionsBytes = I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0; P.ConditionsOffset = C.CanonicalBytes - P.ConditionsBytes;
	std::copy(I.FactBindings.begin(), I.FactBindings.end(), P.Bindings.begin()); RuntimePlanningCanonical::Encode(I, P.Canonical);
	P.Stats = {static_cast<std::uint32_t>(I.GoapActions.size()), static_cast<std::uint32_t>(I.Htn.Primitives.size()), static_cast<std::uint32_t>(I.Htn.Compounds.size()), static_cast<std::uint32_t>(I.Htn.Methods.size()), static_cast<std::uint32_t>(I.Htn.Subtasks.size()), static_cast<std::uint32_t>(I.FactBindings.size()), I.AllowedFacts, RuntimePlanningPreparation::References(I), !I.FactBindings.empty()};
	P.RetainedBytes = RuntimeSupport::SharedAllocationSize<FRuntimePlanningProgram>() + sizeof(P) + P.Canonical.size() + P.Bindings.size() * sizeof(FRuntimePlanningFactBinding) +
		(I.Kind == EPlanningProgramKind::Goap ? P.Goap.GetStorageBytes() - sizeof(P.Goap) : P.Htn.GetPreparedStorageBytes() - sizeof(P.Htn));
	Out = std::move(Candidate); return {};
}
FRuntimePlanningProgramDiagnostic FRuntimePlanningProgram::MeasureCanonical(std::span<const std::byte> B, const FRuntimePlanningProgramLimits& L, FRuntimePlanningProgramCapacity& Out) noexcept
{
	if (!RuntimePlanningPreparation::ValidLimits(L)) { return {EPlanningProgramStatus::InvalidConfiguration}; }
	if (RuntimePlanningCanonical::Overlap(B.data(), B.size(), &Out, sizeof(Out)) || RuntimePlanningCanonical::Overlap(&L, sizeof(L), &Out, sizeof(Out))) { return {EPlanningProgramStatus::InvalidInput}; }
	RuntimePlanningCanonical::FDecoded Parsed; auto D = RuntimePlanningCanonical::Parse(B, L, Parsed); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	FRuntimePlanningProgramLimits Construction;
	ConditionVM::FConditionBundleCapacity Conditions;
	D = RuntimePlanningPreparation::DecodeLimits(Parsed.Conditions, L, Construction, Conditions); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	FRuntimePlanningProgramCapacity C; D = RuntimePlanningPreparation::Measure(Parsed.Input, Construction, Parsed.Conditions.size(), false, C); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	C.ColdPeakBytes = (std::max)(Conditions.ColdPeakBytes, Conditions.ReservedBytes + C.ColdPeakBytes);
	C.AllocationCount += Conditions.AllocationCount;
	C.ColdScratchBytes += Conditions.ReservedBytes;
	Out = C; return {};
}
FRuntimePlanningProgramDiagnostic FRuntimePlanningProgram::Decode(std::span<const std::byte> B, const FRuntimePlanningProgramLimits& L, FRuntimePlanningProgramLease& Out) noexcept
{
	if (RuntimePlanningCanonical::Overlap(B.data(), B.size(), &Out, sizeof(Out))) { return {EPlanningProgramStatus::InvalidInput}; }
	FRuntimePlanningProgramCapacity C; auto D = MeasureCanonical(B, L, C); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	RuntimePlanningCanonical::FDecoded Parsed; D = RuntimePlanningCanonical::Parse(B, L, Parsed); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	FRuntimePlanningProgramLimits Construction;
	ConditionVM::FConditionBundleCapacity Conditions;
	D = RuntimePlanningPreparation::DecodeLimits(Parsed.Conditions, L, Construction, Conditions); if (D.Status != EPlanningProgramStatus::Ready) { return D; }
	if (!Parsed.Conditions.empty())
	{
		const auto Status = ConditionVM::FConditionBundle::Decode(Parsed.Conditions, {}, Parsed.Input.Conditions);
		if (Status.Status != ConditionVM::EConditionBundleStatus::Ready) { return {Status.Status == ConditionVM::EConditionBundleStatus::AllocationFailure ? EPlanningProgramStatus::AllocationFailure : EPlanningProgramStatus::CorruptData}; }
	}
	return Prepare(Parsed.Input, Construction, Out);
}
FRuntimePlanningProgramKey FRuntimePlanningProgram::GetKey() const noexcept { return Data ? Data->Key : FRuntimePlanningProgramKey{}; }
EPlanningProgramKind FRuntimePlanningProgram::GetKind() const noexcept { return Data ? Data->Kind : EPlanningProgramKind::Goap; }
FRuntimePlanningProgramStats FRuntimePlanningProgram::GetStats() const noexcept { return Data ? Data->Stats : FRuntimePlanningProgramStats{}; }
std::span<const std::byte> FRuntimePlanningProgram::GetCanonicalBytes() const noexcept { return Data ? std::span<const std::byte>{Data->Canonical} : std::span<const std::byte>{}; }
std::size_t FRuntimePlanningProgram::GetRetainedBytes() const noexcept { return Data ? Data->RetainedBytes : 0; }
}
