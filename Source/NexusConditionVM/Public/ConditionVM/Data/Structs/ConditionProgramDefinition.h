#pragma once

#include "Blackboard/Data/BlackboardTypes.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionResultKind.h"

#include <cstddef>
#include <optional>
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionProgramDefinition
{
	FConditionAbiVersion Version = FConditionAbi::Version;
	EConditionResultKind ResultKind = EConditionResultKind::Bool;
	std::span<const std::byte> Bytes{};
	std::optional<Blackboard::FBlackboardLayoutHash> AgentHash{};
	std::optional<Blackboard::FBlackboardLayoutHash> SquadHash{};
};
}
