#include "AIRuntime/RuntimeBlackboardBindings.h"
#include "RuntimeBlackboardNumericValue.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
bool BlackboardBindingValueValid(Blackboard::EBlackboardValueType Type, std::uint32_t Bits) noexcept
{
	if (Type == Blackboard::EBlackboardValueType::Bool) { return Bits <= 1; }
	if (Type == Blackboard::EBlackboardValueType::Int32) { return true; }
	return Type == Blackboard::EBlackboardValueType::Float32 && std::isfinite(std::bit_cast<float>(Bits));
}
bool BlackboardBindingSameSlot(const FRuntimeBlackboardBindingTemplate& A, const FRuntimeBlackboardBindingTemplate& B) noexcept
{
	return A.Source == B.Source && A.AgentId == B.AgentId && A.BoardId == B.BoardId && A.BoardKind == B.BoardKind;
}
}
FRuntimeBlackboardBindings::~FRuntimeBlackboardBindings() noexcept = default;
ERuntimeBlackboardBindingsStatus FRuntimeBlackboardBindings::Measure(const FRuntimeBlackboardBindingsInput& Input,
	const FRuntimeBlackboardBindingsLimits& Limits, FRuntimeBlackboardBindingsCapacity& Out) noexcept
{
	if (!Limits.MaxTemplates || Limits.MaxTemplates > 32 || !Limits.MaxRowsPerTemplate || Limits.MaxRowsPerTemplate > 64
		|| !Limits.MaxRows || Limits.MaxRows > 2048 || !Limits.MaxRetainedBytes || Limits.MaxRetainedBytes > 512 * 1024) { return ERuntimeBlackboardBindingsStatus::InvalidConfiguration; }
	if (Input.Templates.size() > Limits.MaxTemplates) { return ERuntimeBlackboardBindingsStatus::CapacityExceeded; }
	std::size_t Rows = 0;
	for (std::size_t Index = 0; Index < Input.Templates.size(); ++Index)
	{
		const auto& Template = Input.Templates[Index];
		if (Template.Kind > ERuntimeBlackboardBindingKind::UtilityFacts || !Template.Source.Id || !Template.Source.Generation || !Template.Source.Connection
			|| !Template.AgentId || !Template.BoardId || !Template.Bundle.Id || !Template.Bundle.Revision
			|| Template.BoardKind > Blackboard::EBlackboardKind::Squad || Template.Rows.empty()) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
		if (Template.Rows.size() > Limits.MaxRowsPerTemplate || Template.Rows.size() > Limits.MaxRows - Rows) { return ERuntimeBlackboardBindingsStatus::CapacityExceeded; }
		Rows += Template.Rows.size();
		if (Template.BoardSubjectId && (Template.Kind != ERuntimeBlackboardBindingKind::UtilityFacts || Template.BoardKind != Blackboard::EBlackboardKind::Squad)) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
		const ConditionVM::FConditionBundle* Bundle = nullptr;
		for (const auto& Lease : Input.Bundles) { if (Lease && Lease->GetKey() == Template.Bundle) { Bundle = Lease.get(); break; } }
		if (!Bundle) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
		const auto& Layout = Template.BoardKind == Blackboard::EBlackboardKind::Agent ? Bundle->GetAgentLayout() : Bundle->GetSquadLayout();
		const Utility::FUtilityRuntimeProfile* Profile = nullptr;
		if (Template.Kind == ERuntimeBlackboardBindingKind::UtilityFacts)
		{
			if (!Template.UtilityProfileSchema || Template.AudienceId) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
			for (const auto& Lease : Input.UtilityProfiles) { if (Lease && Lease->GetCooked().GetSchemaFingerprint() == Template.UtilityProfileSchema) { Profile = Lease.get(); break; } }
			if (!Profile) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
			std::size_t FactRows = Template.Rows.size();
			for (std::size_t Prior = 0; Prior < Index; ++Prior)
			{
				const auto& Other = Input.Templates[Prior];
				if (Other.Kind == Template.Kind && Other.Source == Template.Source && Other.AgentId == Template.AgentId)
				{
					if (Other.UtilityProfileSchema != Template.UtilityProfileSchema) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
					FactRows += Other.Rows.size();
				}
			}
			if (FactRows > Utility::FUtilityProfileLimits::MaxFacts) { return ERuntimeBlackboardBindingsStatus::CapacityExceeded; }
		}
		else if (!Template.AudienceId || Template.UtilityProfileSchema) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
		for (std::size_t RowIndex = 0; RowIndex < Template.Rows.size(); ++RowIndex)
		{
			const auto& Row = Template.Rows[RowIndex]; const auto* Field = Layout.GetKey(Row.Field);
			if (!Field || Field->Type != Row.Type || !BlackboardBindingValueValid(Row.Type, Row.UnavailableBits)) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
			if (Template.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection)
			{
				if (!Row.Writer || Row.Writer != Field->Writer || Row.UtilityFact || Row.Projection > ERuntimeBeliefBoardProjection::TrackState
					|| (Row.Projection == ERuntimeBeliefBoardProjection::Available && Row.Type != Blackboard::EBlackboardValueType::Bool)
					|| (Row.Projection == ERuntimeBeliefBoardProjection::Confidence && Row.Type != Blackboard::EBlackboardValueType::Float32)
					|| (Row.Projection == ERuntimeBeliefBoardProjection::TrackState && Row.Type != Blackboard::EBlackboardValueType::Int32)) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
			}
			else
			{
				const auto* Fact = Profile->GetCooked().FindFact(Row.UtilityFact);
				if (!Fact || Row.Writer || Row.FactSource == Utility::EUtilityFactSource::SanitizedTarget || Fact->Source != Row.FactSource
					|| static_cast<unsigned>(Fact->Type) != static_cast<unsigned>(Row.Type)
					|| !Fact->Accepts(RuntimeBlackboardNumericValue(Row.Type, Row.UnavailableBits))) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
			}
			for (std::size_t Prior = 0; Prior < RowIndex; ++Prior) { if (Template.Rows[Prior].Field == Row.Field) { return ERuntimeBlackboardBindingsStatus::InvalidBinding; } }
			for (std::size_t PriorTemplate = 0; PriorTemplate <= Index; ++PriorTemplate)
			{
				const auto& Prior = Input.Templates[PriorTemplate];
				if (Prior.Kind != Template.Kind || Prior.Source != Template.Source || Prior.AgentId != Template.AgentId) { continue; }
				const auto Prefix = PriorTemplate == Index ? RowIndex : Prior.Rows.size();
				for (std::size_t PriorRow = 0; PriorRow < Prefix; ++PriorRow)
				{
					if ((Template.Kind == ERuntimeBlackboardBindingKind::UtilityFacts && Prior.Rows[PriorRow].UtilityFact == Row.UtilityFact)
					|| (Template.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection && BlackboardBindingSameSlot(Prior, Template) && Prior.Rows[PriorRow].Field == Row.Field))
					{ return ERuntimeBlackboardBindingsStatus::InvalidBinding; }
				}
			}
		}
	}
	if (Input.Templates.empty()) { Out = {}; return ERuntimeBlackboardBindingsStatus::Ready; }
	const auto Reserved = RuntimeSupport::SharedAllocationSize<FRuntimeBlackboardBindings>() + Input.Templates.size() * sizeof(FRuntimeBlackboardBindingTemplate) + Rows * sizeof(FRuntimeBlackboardBindingRow);
	if (Reserved > Limits.MaxRetainedBytes || Reserved > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)())) { return ERuntimeBlackboardBindingsStatus::CapacityExceeded; }
	Out = {Reserved, 3}; return ERuntimeBlackboardBindingsStatus::Ready;
}
ERuntimeBlackboardBindingsStatus FRuntimeBlackboardBindings::Prepare(const FRuntimeBlackboardBindingsInput& Input,
	const FRuntimeBlackboardBindingsLimits& Limits, FRuntimeBlackboardBindingsLease& Out) noexcept
{
	FRuntimeBlackboardBindingsCapacity Capacity; const auto Status = Measure(Input, Limits, Capacity);
	if (Status != ERuntimeBlackboardBindingsStatus::Ready) { return Status; }
	if (Input.Templates.empty()) { Out.reset(); return ERuntimeBlackboardBindingsStatus::Ready; }
	std::size_t RowCount = 0; for (const auto& Template : Input.Templates) { RowCount += Template.Rows.size(); }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeBlackboardBindings>(FConstructionToken{});
	if (!Candidate || !Candidate->Templates.TryResize(Input.Templates.size()) || !Candidate->Rows.TryResize(RowCount)) { return ERuntimeBlackboardBindingsStatus::AllocationFailure; }
	std::size_t Offset = 0;
	for (std::size_t Index = 0; Index < Input.Templates.size(); ++Index)
	{
		const auto& Template = Input.Templates[Index]; auto& Owned = Candidate->Templates[Index]; Owned = Template;
		std::copy(Template.Rows.begin(), Template.Rows.end(), Candidate->Rows.begin() + Offset);
		Owned.Rows = std::span<const FRuntimeBlackboardBindingRow>{Candidate->Rows.data() + Offset, Template.Rows.size()}; Offset += Template.Rows.size();
		Candidate->bBeliefsProjection |= Template.Kind == ERuntimeBlackboardBindingKind::BeliefsProjection;
		Candidate->bUtilityMappings |= Template.Kind == ERuntimeBlackboardBindingKind::UtilityFacts;
	}
	Candidate->RetainedBytes = Capacity.ReservedBytes; Out = std::move(Candidate); return ERuntimeBlackboardBindingsStatus::Ready;
}
bool FRuntimeBlackboardBindings::ContentEquals(const FRuntimeBlackboardBindings& Other) const noexcept
{
	if (Templates.size() != Other.Templates.size()) { return false; }
	for (std::size_t Index = 0; Index < Templates.size(); ++Index)
	{
		const auto& A = Templates[Index]; const auto& B = Other.Templates[Index];
		if (A.Kind != B.Kind || !BlackboardBindingSameSlot(A, B) || A.AudienceId != B.AudienceId || A.UtilityProfileSchema != B.UtilityProfileSchema
			|| A.Bundle != B.Bundle || A.BoardSubjectId != B.BoardSubjectId || !std::equal(A.Rows.begin(), A.Rows.end(), B.Rows.begin(), B.Rows.end())) { return false; }
	}
	return true;
}
}
