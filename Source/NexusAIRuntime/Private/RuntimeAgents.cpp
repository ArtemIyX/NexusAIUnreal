#include "AIRuntime/RuntimeAgents.h"
#include "RuntimeInstanceState.h"

#include <limits>

namespace Nexus::AIRuntime
{
ERuntimeStatus FInstanceState::FindAgent(FAgentHandle Handle, std::size_t& Out) const noexcept
{
	if (Handle.Instance != OwnerIdentity || Handle.Epoch != DirectoryEpoch || Handle.Slot >= Agents.size())
	{
		return ERuntimeStatus::StaleAgent;
	}
	const FInstanceAgentSlot& Slot = Agents[Handle.Slot];
	if (!Slot.bOccupied || Slot.Generation != Handle.Generation)
	{
		return ERuntimeStatus::StaleAgent;
	}
	Out = Handle.Slot;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FInstanceState::FindAgentSlot(FAgentRegistration Registration, std::size_t& Out) const noexcept
{
	if (Registration.LogicalId == 0 || Registration.Source.Id == 0 || Registration.Source.Generation == 0
		|| Registration.Source.Connection == 0)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (NextAgentOrdinal == std::numeric_limits<std::uint64_t>::max())
	{
		return ERuntimeStatus::GenerationExhausted;
	}
	std::size_t Free = Agents.size();
	for (std::size_t Index = 0; Index < Agents.size(); ++Index)
	{
		const FInstanceAgentSlot& Slot = Agents[Index];
		if (Slot.bOccupied && Slot.Key.Source == Registration.Source && Slot.Key.Id == Registration.LogicalId)
		{
			return ERuntimeStatus::DuplicateAgent;
		}
		if (!Slot.bOccupied && !Slot.bRetired && Free == Agents.size())
		{
			Free = Index;
		}
	}
	if (Free == Agents.size())
	{
		return ERuntimeStatus::AgentCapacity;
	}
	Out = Free;
	return ERuntimeStatus::Ready;
}

void FInstanceState::CommitAgent(std::size_t Index, FAgentRegistration Registration, bool bUtility,
	FAgentRegistrationResult& Out) noexcept
{
	FInstanceAgentSlot& Slot = Agents[Index];
	Slot.Key = {Registration.Source, Registration.LogicalId, NextAgentOrdinal++};
	Slot.bOccupied = true;
	Slot.bUtility = bUtility;
	Out = {FAgentHandle(OwnerIdentity, DirectoryEpoch, static_cast<std::uint32_t>(Index), Slot.Generation), Slot.Key};
}

void FInstanceState::RemoveConnectionAgents(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (Utility && Utility->Captures) { Utility->Captures->RemoveSource(Source); }
	if (Spatial) { Spatial->ClosePeer({Source.Id, Source.Generation, Source.Connection}, Tick); }
	if (Stimulus) { Stimulus->CloseSource(Source, Tick); }
	if (Hearing) { Hearing->CloseSource(Source, Tick); }
	if (Vision) { Vision->CloseSource(Source, Tick); }
	if (Cognition) { Cognition->CloseSource(Source, Tick); }
	if (Planning) { Planning->CloseSource(Source, Tick); }
	if (Actions) { Actions->CloseSource(Source, Tick); }
	if (Blackboard) { Blackboard->CloseSource(Source, Tick); }
	for (std::size_t Index = 0; Index < Agents.size(); ++Index)
	{
		auto& Slot = Agents[Index];
		if (Slot.bOccupied && Slot.bConnectionOwned && Slot.Key.Source == Source)
		{
			static_cast<void>(RemoveAgent(FAgentHandle(OwnerIdentity, DirectoryEpoch, static_cast<std::uint32_t>(Index), Slot.Generation), Tick));
		}
	}
}

ERuntimeStatus FInstanceState::FindAgentLogicalKey(FAgentLogicalKey Key, std::size_t& Out) const noexcept
{
	for (std::size_t Index = 0; Index < Agents.size(); ++Index)
	{
		if (Agents[Index].bOccupied && Agents[Index].Key == Key) { Out = Index; return ERuntimeStatus::Ready; }
	}
	return ERuntimeStatus::StaleAgent;
}

ERuntimeStatus FInstanceState::FindUtility(FAgentHandle Handle, std::size_t& Out) const noexcept
{
	if (!Utility) { return ERuntimeStatus::UtilityDisabled; }
	std::size_t Index = 0;
	const ERuntimeStatus Status = FindAgent(Handle, Index);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (!Agents[Index].bUtility) { return ERuntimeStatus::StaleAgent; }
	Out = Index;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FInstanceState::RemoveAgent(FAgentHandle Handle, std::uint64_t Tick) noexcept
{
	std::size_t Index = 0;
	const ERuntimeStatus Status = FindAgent(Handle, Index);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	RemoveAgentAt(Index, Tick);
	return ERuntimeStatus::Ready;
}

void FInstanceState::RemoveAgentAt(std::size_t Index, std::uint64_t Tick) noexcept
{
	FInstanceAgentSlot& Slot = Agents[Index];
	if (Planning) { Planning->OnAgentRemoved(Slot.Key, Tick); }
	if (Actions) { Actions->OnAgentRemoved(Slot.Key, Tick); }
	if (Blackboard) { Blackboard->OnAgentRemoved(Slot.Key, Tick); }
	if (Slot.bUtility) { Utility->Remove(Index); }
	Slot.Key = {};
	Slot.bOccupied = false;
	Slot.bUtility = false;
	Slot.bConnectionOwned = false;
	if (Slot.Generation == std::numeric_limits<std::uint64_t>::max())
	{
		Slot.bRetired = true;
	}
	else
	{
		++Slot.Generation;
	}
}
}
