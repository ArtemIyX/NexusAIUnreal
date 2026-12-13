#include "RuntimeUtilityState.h"
#include "RuntimeInstanceState.h"
#include "RuntimeBlackboardNumericValue.h"
#include <algorithm>
#include <bit>

namespace Nexus::AIRuntime
{
namespace
{
bool UtilityMappingMatches(const FRuntimeBlackboardBindingTemplate& Template, FAgentSourceKey Source, std::uint64_t AgentId) noexcept
{
	return Template.Kind == ERuntimeBlackboardBindingKind::UtilityFacts && Template.Source == Source && Template.AgentId == AgentId;
}
}
Utility::FUtilityProfileError FRuntimeUtilityState::ValidateMappedProfile(FAgentSourceKey Source, std::uint64_t AgentId,
	const Utility::FUtilityRuntimeProfile& Profile) const noexcept
{
	if (!Bindings) { return {}; }
	std::size_t Count = 0;
	for (const auto& Template : Bindings->GetTemplates())
	{
		if (!UtilityMappingMatches(Template, Source, AgentId)) { continue; }
		if (Profile.GetCooked().GetSchemaFingerprint() != Template.UtilityProfileSchema) { return {Utility::EUtilityProfileStatus::InvalidFact}; }
		for (const auto& Row : Template.Rows)
		{
			const auto* Fact = Profile.GetCooked().FindFact(Row.UtilityFact);
			if (!Fact || Fact->Source != Row.FactSource || static_cast<unsigned>(Fact->Type) != static_cast<unsigned>(Row.Type)
				|| !Fact->Accepts(RuntimeBlackboardNumericValue(Row.Type, Row.UnavailableBits))) { return {Utility::EUtilityProfileStatus::InvalidFact}; }
		}
		Count += Template.Rows.size();
	}
	return Count > Utility::FUtilityProfileLimits::MaxFacts ? Utility::FUtilityProfileError{Utility::EUtilityProfileStatus::CountLimit} : Utility::FUtilityProfileError{};
}
FRuntimeUtilityMappedSlot* FRuntimeUtilityState::MappingCache(std::size_t Index, FAgentLogicalKey Key) noexcept
{
	if (!Bindings) { return nullptr; }
	bool Mapped = false;
	for (const auto& Template : Bindings->GetTemplates()) { Mapped |= UtilityMappingMatches(Template, Key.Source, Key.Id); }
	if (!Mapped) { return nullptr; }
	FRuntimeUtilityMappedSlot* Free = nullptr;
	for (auto& Cache : MappedSlots)
	{
		if (Cache.Slot == Index)
		{
			if (Cache.Key != Key) { Cache = {}; Cache.Slot = static_cast<std::uint32_t>(Index); Cache.Key = Key; }
			return &Cache;
		}
		if (Cache.Slot == UINT32_MAX && !Free) { Free = &Cache; }
	}
	if (Free) { Free->Slot = static_cast<std::uint32_t>(Index); Free->Key = Key; }
	return Free;
}
Utility::FUtilityProfileError FRuntimeUtilityState::SetExternalFacts(std::size_t Index, FAgentLogicalKey Key,
	const Utility::FUtilityRuntimeProfile& Profile, std::span<const Utility::FUtilityFactSample> Facts, bool bWake) noexcept
{
	if (Bindings)
	{
		for (const auto& Template : Bindings->GetTemplates())
		{
			if (!UtilityMappingMatches(Template, Key.Source, Key.Id)) { continue; }
			for (const auto& Fact : Facts)
			{
				for (const auto& Row : Template.Rows) { if (Fact.Id == Row.UtilityFact) { return {Utility::EUtilityProfileStatus::InvalidFact}; } }
			}
		}
	}
	const auto Valid = ValidateMappedProfile(Key.Source, Key.Id, Profile);
	if (Valid) { return Valid; }
	const auto Error = Slots[Index].Kernel.SetFacts(Profile, Facts, bWake);
	if (Error) { return Error; }
	if (auto* Cache = MappingCache(Index, Key))
	{
		std::copy(Facts.begin(), Facts.end(), Cache->External.begin()); Cache->ExternalCount = static_cast<std::uint32_t>(Facts.size());
	}
	return {};
}
Utility::FUtilityProfileError FRuntimeUtilityState::MappedError(std::size_t Index, FAgentLogicalKey Key) const noexcept
{
	for (const auto& Cache : MappedSlots) { if (Cache.Slot == Index && Cache.Key == Key) { return Cache.Error; } }
	return {};
}
void FRuntimeUtilityState::ApplyMappedFacts(FInstanceState& State, std::uint64_t Tick) noexcept
{
	if (!Bindings) { return; }
	for (std::size_t Index = 0; Index < State.Agents.size(); ++Index)
	{
		const auto& Agent = State.Agents[Index]; if (!Agent.bOccupied || !Agent.bUtility) { continue; }
		auto* Cache = MappingCache(Index, Agent.Key); if (!Cache) { continue; }
		auto& Slot = Slots[Index]; const auto Profile = Slot.Kernel.SelectInputProfile(Slot.Preferred);
		Cache->Error = ValidateMappedProfile(Agent.Key.Source, Agent.Key.Id, *Profile);
		if (Cache->Error) { continue; }
		std::array<Utility::FUtilityFactSample, Utility::FUtilityProfileLimits::MaxFacts> Facts;
		std::copy_n(Cache->External.begin(), Cache->ExternalCount, Facts.begin()); std::size_t Count = Cache->ExternalCount;
		for (const auto& Template : Bindings->GetTemplates())
		{
			if (!UtilityMappingMatches(Template, Agent.Key.Source, Agent.Key.Id)) { continue; }
			FRuntimeBoardKey Board; ConditionVM::FConditionBundleLease Bundle; FRuntimeBoardRevision Revision;
			std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> Values; std::size_t ValueCount = 0;
			const bool Current = State.Blackboard && State.Blackboard->ResolveBoard(Template.Source, Template.BoardSubjectId ? Template.BoardSubjectId : Template.AgentId, Template.BoardId, Template.BoardKind, Board, Bundle) == EBlackboardDisposition::Ready
				&& (Template.BoardKind == Blackboard::EBlackboardKind::Squad || Board.Subject == Agent.Key) && Bundle && Bundle->GetKey() == Template.Bundle
				&& State.Blackboard->ReadBoardValues(Board, Values, Revision, ValueCount) == EBlackboardDisposition::Ready && Revision.CommitTick == Tick;
			for (const auto& Row : Template.Rows)
			{
				std::uint32_t Bits = Row.UnavailableBits;
				if (Current)
				{
					for (std::size_t Field = 0; Field < ValueCount; ++Field) { if (Values[Field].Field == Row.Field && Values[Field].Value.Type == Row.Type) { Bits = Values[Field].Value.Bits; break; } }
				}
				if (Count == Facts.size()) { Cache->Error = {Utility::EUtilityProfileStatus::CountLimit}; break; }
				Facts[Count++] = {Row.UtilityFact, static_cast<Utility::EUtilityFactType>(Row.Type), Row.FactSource, RuntimeBlackboardNumericValue(Row.Type, Bits)};
			}
			if (Cache->Error) { break; }
		}
		if (!Cache->Error) { Cache->Error = Slot.Kernel.SetFacts(*Profile, std::span{Facts}.first(Count), false); }
	}
}
}
