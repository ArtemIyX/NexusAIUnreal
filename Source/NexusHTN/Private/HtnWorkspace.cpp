#include "Htn/HtnWorkspace.h"
#include "Data/Structs/HtnAgendaNode.h"
#include "Data/Structs/HtnChoice.h"

namespace Nexus::HTN
{
FHtnWorkspace::FHtnWorkspace(const FHtnWorkspaceLimits& InLimits)
	: Limits(InLimits)
	, Agenda(InLimits.AgendaNodes)
	, Choices(InLimits.Choices)
	, Steps(InLimits.Steps)
	, Trace(InLimits.TraceEntries)
{
}

FHtnWorkspace::~FHtnWorkspace() = default;
}
